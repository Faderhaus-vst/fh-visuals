#include "Media.h"
#include "VideoReader.h"

using namespace juce::gl;

namespace fhvis
{
    Media::Media() = default;
    Media::~Media() = default;

    Media::Kind Media::kindFor (const juce::File& f)
    {
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".gif" || ext == ".bmp")
            return Kind::image;
        if (ext == ".mp4" || ext == ".mov" || ext == ".m4v" || ext == ".wmv" || ext == ".avi" || ext == ".mkv" || ext == ".webm")
            return Kind::video;
        if (models::isModelFile (f))
            return Kind::model;
        return Kind::none;
    }

    void Media::setImage (const juce::Image& img)
    {
        std::lock_guard<std::mutex> g (lock);
        pendingImage = img.isValid() ? img.convertedToFormat (juce::Image::ARGB) : juce::Image();
        lastImage = pendingImage;
        imagePending = true;
        videoPending = true;   // Video aus
        pendingVideo.reset();
    }

    void Media::setModel (std::shared_ptr<Mesh> m)
    {
        std::lock_guard<std::mutex> g (lock);
        currentMesh = std::move (m);
        ++meshVer;
    }

    void Media::clearImage()
    {
        std::lock_guard<std::mutex> g (lock);
        clearPending = true;
        imagePending = false;
        lastImage = {};
        videoPending = true;
        pendingVideo.reset();
        imageFile = videoFile = juce::File();
    }

    void Media::clearModel()
    {
        std::lock_guard<std::mutex> g (lock);
        currentMesh.reset();
        modelFile = juce::File();
        ++meshVer;
    }

    void Media::setText (const juce::String& t)
    {
        std::lock_guard<std::mutex> g (lock);
        if (t != currentText)
        {
            currentText = t;
            ++textVer;
        }
    }

    juce::File Media::currentFile (Kind k) const
    {
        std::lock_guard<std::mutex> g (lock);
        return k == Kind::image ? imageFile : k == Kind::video ? videoFile : k == Kind::model ? modelFile : juce::File();
    }

    bool Media::loadFile (const juce::File& f, juce::String& error)
    {
        switch (kindFor (f))
        {
            case Kind::image:
            {
                auto img = juce::ImageFileFormat::loadFrom (f);
                if (! img.isValid()) { error = "Could not read image"; return false; }
                // sehr große Bilder verkleinern (GPU-Speicher, Upload)
                if (img.getWidth() > 4096 || img.getHeight() > 4096)
                {
                    const float s = 4096.0f / (float) std::max (img.getWidth(), img.getHeight());
                    img = img.rescaled ((int) (img.getWidth() * s), (int) (img.getHeight() * s), juce::Graphics::highResamplingQuality);
                }
                setImage (img);
                std::lock_guard<std::mutex> g (lock);
                imageFile = f;
                videoFile = juce::File();
                return true;
            }
            case Kind::video:
            {
                auto v = std::make_unique<VideoReader>();
                if (! v->open (f, error))
                    return false;
                std::lock_guard<std::mutex> g (lock);
                pendingVideo = std::move (v);
                videoPending = true;
                videoFile = f;
                imageFile = juce::File();
                return true;
            }
            case Kind::model:
            {
                auto m = models::load (f, error);
                if (m == nullptr)
                    return false;
                setModel (m);
                std::lock_guard<std::mutex> g (lock);
                modelFile = f;
                return true;
            }
            case Kind::none:
            default:
                error = "Unsupported file type";
                return false;
        }
    }

    juce::Image Media::imageCopy() const                { std::lock_guard<std::mutex> g (lock); return lastImage; }
    std::shared_ptr<const Mesh> Media::mesh() const   { std::lock_guard<std::mutex> g (lock); return currentMesh; }
    uint32_t Media::meshVersion() const               { std::lock_guard<std::mutex> g (lock); return meshVer; }
    juce::String Media::text() const                  { std::lock_guard<std::mutex> g (lock); return currentText; }
    uint32_t Media::textVersion() const               { std::lock_guard<std::mutex> g (lock); return textVer; }

    void Media::update (double time)
    {
        juce::Image img;
        bool doClear = false;
        {
            std::lock_guard<std::mutex> g (lock);
            if (imagePending) { img = pendingImage; pendingImage = {}; imagePending = false; }
            doClear = clearPending;
            clearPending = false;
            if (videoPending)
            {
                video = std::move (pendingVideo);
                videoPending = false;
            }
        }

        if (doClear)
        {
            imageTex.release();
            ++imgVersion;
        }

        if (img.isValid())
        {
            const int w = img.getWidth(), h = img.getHeight();
            std::vector<uint8_t> px ((size_t) w * h * 4);
            {
                juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
                for (int y = 0; y < h; ++y)   // GL: unten zuerst
                    std::memcpy (px.data() + (size_t) (h - 1 - y) * w * 4, bd.getLinePointer (y), (size_t) w * 4);
            }
            imageTex.create (w, h, GL_SRGB8_ALPHA8, true, false, px.data(), GL_BGRA, GL_UNSIGNED_BYTE);
            imageTex.setFilter (true, true);
            ++imgVersion;
        }

        if (video != nullptr)
        {
            int w = 0, h = 0;
            if (video->frameAt (time, videoFrame, w, h))
            {
                if (imageTex.id == 0 || imageTex.w != w || imageTex.h != h)
                    imageTex.create (w, h, GL_SRGB8_ALPHA8, true, false);
                // Media Foundation liefert RGB32 von oben nach unten: Zeilen umdrehen beim Hochladen
                std::vector<uint8_t> flipped (videoFrame.size());
                for (int y = 0; y < h; ++y)
                    std::memcpy (flipped.data() + (size_t) (h - 1 - y) * w * 4, videoFrame.data() + (size_t) y * w * 4, (size_t) w * 4);
                for (size_t i = 3; i < flipped.size(); i += 4)
                    flipped[i] = 255;
                imageTex.upload (flipped.data(), GL_BGRA, GL_UNSIGNED_BYTE);
                imageTex.setFilter (true, true);
                ++imgVersion;
            }
        }
    }

    void Media::releaseGl()
    {
        imageTex.release();
    }
}
