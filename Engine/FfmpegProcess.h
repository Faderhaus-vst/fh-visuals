#pragma once

// Linux: ffmpeg/ffprobe des Systems als Hilfsprogramm (Gegenstück zu Media Foundation unter Windows).
// Rohdaten gehen über einen Socket statt einer Pipe: bricht ffmpeg ab, bekommt der Host kein SIGPIPE.

#include <juce_core/juce_core.h>
#include <cerrno>
#include <fcntl.h>
#include <string>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

class FfmpegProcess
{
public:
    enum class Direction { write, read };   // wir schreiben nach stdin bzw. lesen von stdout

    ~FfmpegProcess()   { kill(); }

    bool start (const juce::StringArray& args, Direction direction)
    {
        kill();
        int fds[2];
        if (socketpair (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0)
            return false;

        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init (&actions);
        const bool toChild = direction == Direction::write;
        posix_spawn_file_actions_adddup2 (&actions, fds[1], toChild ? 0 : 1);
        posix_spawn_file_actions_addopen (&actions, toChild ? 1 : 0, "/dev/null", toChild ? O_WRONLY : O_RDONLY, 0);
        posix_spawn_file_actions_addopen (&actions, 2, "/dev/null", O_WRONLY, 0);

        std::vector<std::string> text;
        for (auto& a : args) text.push_back (a.toStdString());
        std::vector<char*> argv;
        for (auto& t : text) argv.push_back (t.data());
        argv.push_back (nullptr);

        const int result = posix_spawnp (&pid, argv[0], &actions, nullptr, argv.data(), environ);
        posix_spawn_file_actions_destroy (&actions);
        ::close (fds[1]);
        if (result != 0)
        {
            ::close (fds[0]);
            pid = -1;
            return false;
        }
        fd = fds[0];
        return true;
    }

    bool isRunning() const   { return pid > 0; }

    bool write (const void* data, size_t size)
    {
        auto* p = static_cast<const char*> (data);
        while (size > 0 && fd >= 0)
        {
            const auto n = ::send (fd, p, size, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            p += n;
            size -= (size_t) n;
        }
        return size == 0;
    }

    /** Liest genau size Bytes; false = Ende oder Fehler. */
    bool read (void* data, size_t size)
    {
        auto* p = static_cast<char*> (data);
        while (size > 0 && fd >= 0)
        {
            const auto n = ::recv (fd, p, size, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            p += n;
            size -= (size_t) n;
        }
        return size == 0;
    }

    /** Eingabe schließen und auf das Ende warten. true = Exit-Code 0. */
    bool finish()
    {
        closeFd();
        if (pid <= 0) return false;
        int status = 0;
        while (waitpid (pid, &status, 0) < 0 && errno == EINTR) {}
        pid = -1;
        return WIFEXITED (status) && WEXITSTATUS (status) == 0;
    }

    void kill()
    {
        if (pid > 0) ::kill (pid, SIGKILL);
        finish();
    }

    /** Von einem anderen Thread: laufendes read()/write() beenden (aufräumen macht danach kill()). */
    void interrupt()   { if (fd >= 0) ::shutdown (fd, SHUT_RDWR); }

    //==================================================================================================================
    /** Ganze Ausgabe eines kurzen Aufrufs; leer = Programm fehlt oder Fehler. */
    static juce::String output (const juce::StringArray& args)
    {
        FfmpegProcess p;
        if (! p.start (args, Direction::read))
            return {};
        juce::MemoryOutputStream out;
        char buffer[4096];
        for (;;)
        {
            const auto n = ::recv (p.fd, buffer, sizeof (buffer), 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            out.write (buffer, (size_t) n);
        }
        return p.finish() ? out.toString() : juce::String();
    }

    static const char* missing()   { return "ffmpeg is not installed (install the package \"ffmpeg\")"; }

    /** H.264-Encoder dieser ffmpeg-Fassung ("" = keiner). Einmal gefragt, dann gemerkt. */
    static juce::String h264Encoder()
    {
        static const juce::String name = []
        {
            const auto list = output ({ "ffmpeg", "-hide_banner", "-encoders" });
            for (auto* n : { "libx264", "libopenh264" })
                if (list.contains (n)) return juce::String (n);
            return juce::String();
        }();
        return name;
    }

    struct Info
    {
        bool ok = false, hasVideo = false, hasAudio = false;
        int width = 0, height = 0;
        double fps = 0.0, seconds = 0.0;
        juce::String videoCodec, audioCodec;
    };

    static Info inspect (const juce::File& file)
    {
        Info info;
        const auto json = juce::JSON::parse (output ({ "ffprobe", "-v", "error", "-of", "json", "-show_entries",
                                                       "stream=codec_type,codec_name,width,height,avg_frame_rate:format=duration",
                                                       "file:" + file.getFullPathName() }));
        if (auto* streams = json["streams"].getArray())
            for (auto& s : *streams)
            {
                if (s["codec_type"].toString() == "video" && ! info.hasVideo)
                {
                    info.hasVideo = true;
                    info.width = (int) s["width"];
                    info.height = (int) s["height"];
                    info.videoCodec = s["codec_name"].toString();
                    const auto rate = s["avg_frame_rate"].toString();
                    const auto den = rate.fromFirstOccurrenceOf ("/", false, false).getDoubleValue();
                    info.fps = den > 0.0 ? rate.getDoubleValue() / den : 0.0;
                }
                else if (s["codec_type"].toString() == "audio" && ! info.hasAudio)
                {
                    info.hasAudio = true;
                    info.audioCodec = s["codec_name"].toString();
                }
            }
        info.seconds = json["format"]["duration"].toString().getDoubleValue();
        info.ok = info.hasVideo && info.width > 0 && info.height > 0;
        return info;
    }

private:
    pid_t pid = -1;
    int fd = -1;
    void closeFd()   { if (fd >= 0) { ::close (fd); fd = -1; } }
};
