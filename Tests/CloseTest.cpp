// FH Visuals: Plugin entfernen, während im Hintergrund der Szenen-Katalog lädt. Bis 0.1.1 benutzte der Download danach
// gelöschten Speicher (Absturz des Hosts). Ein kleiner Server auf diesem Rechner nimmt die Verbindung an und antwortet
//   1. nie, 2. mit einem Katalog, der tröpfelt. In beiden Fällen muss das Entfernen schnell gehen und danach Ruhe sein.

#include "VisualsProcessor.h"
#include <atomic>
#include <csignal>
#include <iostream>
#include <thread>

using namespace juce;
using namespace fhvis;

namespace
{
    int failures = 0;
    void check (bool ok, const String& what)
    {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }

    void setEnv (const char* name, const String& value)
    {
       #ifdef _WIN32
        _putenv_s (name, value.toRawUTF8());
       #else
        setenv (name, value.toRawUTF8(), 1);
       #endif
    }

    struct SlowServer
    {
        SlowServer()
        {
            listener.createListener (0, "127.0.0.1");
            port = listener.getBoundPort();
            worker = std::thread ([this]
            {
                while (! quit)
                {
                    if (listener.waitUntilReady (true, 50) != 1) continue;
                    std::unique_ptr<StreamingSocket> s (listener.waitForNextConnection());
                    if (s == nullptr) continue;
                    const int mine = round;   // nächste Runde: diese Verbindung ist erledigt
                    ++connections;
                    if (drip)
                    {
                        const String head ("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 100000\r\n\r\n");
                        s->write (head.toRawUTF8(), (int) head.getNumBytesAsUTF8());
                    }
                    for (int i = 0; i < 200 && ! quit && round == mine && s->isConnected(); ++i)
                    {
                        if (drip && s->write (" ", 1) != 1) break;
                        Thread::sleep (50);
                    }
                }
            });
        }
        ~SlowServer() { quit = true; worker.join(); }

        StreamingSocket listener;
        int port = 0;
        std::atomic<bool> quit { false }, drip { false };
        std::atomic<int> connections { 0 }, round { 0 };
        std::thread worker;
    };
}

int main()
{
   #ifndef _WIN32
    std::signal (SIGPIPE, SIG_IGN);   // der Test-Server schreibt noch, wenn das Plugin schon aufgelegt hat
   #endif
    ScopedJuceInitialiser_GUI gui;
    const auto root = File::getSpecialLocation (File::tempDirectory).getChildFile ("fhvis-close-test");
    root.deleteRecursively();
    setEnv ("FHVIS_SCENES_ROOT", root.getFullPathName());

    SlowServer server;
    setEnv ("FHVIS_CATALOG_URL", "http://127.0.0.1:" + String (server.port) + "/scenes.json");

    for (int round = 0; round < 6; ++round)
    {
        server.round = round;
        server.drip = round % 2 == 1;
        const int before = server.connections;
        auto processor = std::make_unique<VisualsProcessor>();
        processor->setRateAndBufferSizeDetails (48000.0, 512);
        processor->prepareToPlay (48000.0, 512);
        std::unique_ptr<AudioProcessorEditor> editor (processor->createEditorAndMakeActive());
        for (int i = 0; i < 100 && server.connections == before; ++i)
            Thread::sleep (20);
        check (server.connections > before, "Katalog wird geladen, Runde " + String (round + 1));
        Thread::sleep (100);

        const auto start = Time::getMillisecondCounter();
        editor.reset();
        processor.reset();
        const auto took = (int) (Time::getMillisecondCounter() - start);
        check (took < 5000, String (server.drip ? "Katalog tröpfelt" : "Server antwortet nicht") + ": entfernt nach " + String (took) + " ms");
    }
    root.deleteRecursively();
    std::cout << (failures == 0 ? "ALLES OK" : "FEHLER") << std::endl;
    return failures == 0 ? 0 : 1;
}
