// FH Visuals Engine: 3D-Modelle laden (OBJ, STL, PLY, glTF 2.0 / GLB) – eigene kleine Leser, nur Geometrie.

#include "Media.h"
#include "scenes/SceneCommon.h"
#include <cmath>
#include <map>

namespace fhvis
{
    //==================================================================================================================
    void Mesh::normalise()
    {
        const size_t n = numVertices();
        if (n == 0)
            return;
        float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f };
        for (size_t i = 0; i < n; ++i)
            for (int c = 0; c < 3; ++c)
            {
                mn[c] = std::min (mn[c], positions[i * 3 + (size_t) c]);
                mx[c] = std::max (mx[c], positions[i * 3 + (size_t) c]);
            }
        const float cx = 0.5f * (mn[0] + mx[0]), cy = 0.5f * (mn[1] + mx[1]), cz = 0.5f * (mn[2] + mx[2]);
        float r = 1e-6f;
        for (size_t i = 0; i < n; ++i)
        {
            positions[i * 3] -= cx; positions[i * 3 + 1] -= cy; positions[i * 3 + 2] -= cz;
            const float d = positions[i * 3] * positions[i * 3] + positions[i * 3 + 1] * positions[i * 3 + 1] + positions[i * 3 + 2] * positions[i * 3 + 2];
            r = std::max (r, d);
        }
        const float s = 1.0f / std::sqrt (r);
        for (auto& p : positions)
            p *= s;

        if (normals.size() != positions.size())
        {
            normals.assign (positions.size(), 0.0f);
            for (size_t t = 0; t + 2 < indices.size(); t += 3)
            {
                const uint32_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
                if (a >= n || b >= n || c >= n) continue;
                const float* pa = &positions[a * 3]; const float* pb = &positions[b * 3]; const float* pc = &positions[c * 3];
                const float e1[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] }, e2[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
                const float nn[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
                for (uint32_t v : { a, b, c })
                    for (int k = 0; k < 3; ++k)
                        normals[v * 3 + (uint32_t) k] += nn[k];   // flächengewichtet
            }
            for (size_t i = 0; i < n; ++i)
            {
                float* nn = &normals[i * 3];
                const float l = std::sqrt (nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                if (l > 1e-12f) { nn[0] /= l; nn[1] /= l; nn[2] /= l; } else { nn[1] = 1.0f; }
            }
        }
    }

    namespace models
    {
        namespace
        {
            // Flache Dreieckslisten (STL) zusammenfassen, damit glatte Normalen möglich sind
            void weld (Mesh& m)
            {
                std::map<std::tuple<int64_t, int64_t, int64_t>, uint32_t> map;
                std::vector<float> pos;
                std::vector<uint32_t> remap (m.numVertices());
                for (size_t i = 0; i < m.numVertices(); ++i)
                {
                    const auto key = std::make_tuple ((int64_t) std::llround (m.positions[i * 3] * 1e5), (int64_t) std::llround (m.positions[i * 3 + 1] * 1e5),
                                                      (int64_t) std::llround (m.positions[i * 3 + 2] * 1e5));
                    auto it = map.find (key);
                    if (it == map.end())
                    {
                        const auto idx = (uint32_t) (pos.size() / 3);
                        map.emplace (key, idx);
                        pos.insert (pos.end(), { m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2] });
                        remap[i] = idx;
                    }
                    else remap[i] = it->second;
                }
                for (auto& i : m.indices) i = remap[i];
                m.positions = std::move (pos);
                m.normals.clear();
            }

            std::shared_ptr<Mesh> loadObj (const juce::File& f, juce::String& error)
            {
                auto m = std::make_shared<Mesh>();
                juce::StringArray lines;
                f.readLines (lines);
                std::vector<float> v;
                for (auto& line : lines)
                {
                    auto l = line.trim();
                    if (l.startsWith ("v "))
                    {
                        auto t = juce::StringArray::fromTokens (l.substring (2), " \t", "");
                        t.removeEmptyStrings();
                        if (t.size() >= 3)
                            v.insert (v.end(), { t[0].getFloatValue(), t[1].getFloatValue(), t[2].getFloatValue() });
                    }
                    else if (l.startsWith ("f "))
                    {
                        auto t = juce::StringArray::fromTokens (l.substring (2), " \t", "");
                        t.removeEmptyStrings();
                        std::vector<uint32_t> face;
                        const int nv = (int) (v.size() / 3);
                        for (auto& tok : t)
                        {
                            int idx = tok.upToFirstOccurrenceOf ("/", false, false).getIntValue();
                            idx = idx < 0 ? nv + idx : idx - 1;
                            if (idx >= 0 && idx < nv) face.push_back ((uint32_t) idx);
                        }
                        for (size_t k = 1; k + 1 < face.size(); ++k)
                            m->indices.insert (m->indices.end(), { face[0], face[k], face[k + 1] });
                    }
                }
                m->positions = std::move (v);
                if (m->indices.empty()) { error = "OBJ has no faces"; return {}; }
                return m;
            }

            std::shared_ptr<Mesh> loadStl (const juce::File& f, juce::String& error)
            {
                juce::MemoryBlock data;
                f.loadFileAsData (data);
                auto m = std::make_shared<Mesh>();
                const auto* bytes = (const uint8_t*) data.getData();
                const size_t size = data.getSize();
                bool binary = size >= 84;
                uint32_t tris = 0;
                if (binary)
                {
                    std::memcpy (&tris, bytes + 80, 4);
                    binary = (size_t) 84 + (size_t) tris * 50 == size;
                }
                if (binary)
                {
                    for (uint32_t t = 0; t < tris; ++t)
                    {
                        const uint8_t* p = bytes + 84 + (size_t) t * 50 + 12;
                        for (int k = 0; k < 9; ++k) { float x; std::memcpy (&x, p + k * 4, 4); m->positions.push_back (x); }
                        const auto base = t * 3;
                        m->indices.insert (m->indices.end(), { base, base + 1, base + 2 });
                    }
                }
                else
                {
                    auto text = data.toString();
                    auto tokens = juce::StringArray::fromTokens (text, " \t\r\n", "");
                    tokens.removeEmptyStrings();
                    for (int i = 0; i + 3 < tokens.size(); ++i)
                        if (tokens[i] == "vertex")
                        {
                            m->positions.insert (m->positions.end(), { tokens[i + 1].getFloatValue(), tokens[i + 2].getFloatValue(), tokens[i + 3].getFloatValue() });
                            i += 3;
                        }
                    for (uint32_t i = 0; i + 2 < (uint32_t) (m->positions.size() / 3); i += 3)
                        m->indices.insert (m->indices.end(), { i, i + 1, i + 2 });
                }
                if (m->indices.empty()) { error = "STL has no triangles"; return {}; }
                weld (*m);
                return m;
            }

            std::shared_ptr<Mesh> loadPly (const juce::File& f, juce::String& error)
            {
                juce::MemoryBlock data;
                f.loadFileAsData (data);
                const char* c = (const char*) data.getData();
                const size_t size = data.getSize();
                const char* endHeader = nullptr;
                for (size_t i = 0; i + 10 < size; ++i)
                    if (std::memcmp (c + i, "end_header", 10) == 0) { endHeader = c + i; break; }
                if (endHeader == nullptr) { error = "PLY header missing"; return {}; }
                const juce::String header (c, (size_t) (endHeader - c));
                const char* body = endHeader + 10;
                while (body < c + size && *body != '\n') ++body;
                ++body;

                auto lines = juce::StringArray::fromLines (header);
                bool ascii = header.contains ("format ascii"), binLE = header.contains ("binary_little_endian");
                if (! ascii && ! binLE) { error = "PLY: only ASCII or binary little endian"; return {}; }
                int nVert = 0, nFace = 0;
                struct Prop { juce::String type, name; juce::String countType, itemType; bool list = false; };
                std::vector<Prop> vprops, fprops;
                std::vector<Prop>* cur = nullptr;
                for (auto& l : lines)
                {
                    auto t = juce::StringArray::fromTokens (l.trim(), " ", "");
                    if (t.size() >= 3 && t[0] == "element")
                    {
                        if (t[1] == "vertex") { nVert = t[2].getIntValue(); cur = &vprops; }
                        else if (t[1] == "face") { nFace = t[2].getIntValue(); cur = &fprops; }
                        else cur = nullptr;
                    }
                    else if (t.size() >= 3 && t[0] == "property" && cur != nullptr)
                    {
                        Prop p;
                        if (t[1] == "list" && t.size() >= 5) { p.list = true; p.countType = t[2]; p.itemType = t[3]; p.name = t[4]; }
                        else { p.type = t[1]; p.name = t[2]; }
                        cur->push_back (p);
                    }
                }
                auto typeSize = [] (const juce::String& t) -> int
                {
                    if (t == "char" || t == "uchar" || t == "int8" || t == "uint8") return 1;
                    if (t == "short" || t == "ushort" || t == "int16" || t == "uint16") return 2;
                    if (t == "double" || t == "float64") return 8;
                    return 4;
                };
                auto readBin = [] (const uint8_t*& p, const juce::String& t) -> double
                {
                    double v = 0;
                    if (t == "char" || t == "int8") { v = (int8_t) *p; p += 1; }
                    else if (t == "uchar" || t == "uint8") { v = *p; p += 1; }
                    else if (t == "short" || t == "int16") { int16_t x; std::memcpy (&x, p, 2); v = x; p += 2; }
                    else if (t == "ushort" || t == "uint16") { uint16_t x; std::memcpy (&x, p, 2); v = x; p += 2; }
                    else if (t == "int" || t == "int32") { int32_t x; std::memcpy (&x, p, 4); v = x; p += 4; }
                    else if (t == "uint" || t == "uint32") { uint32_t x; std::memcpy (&x, p, 4); v = x; p += 4; }
                    else if (t == "double" || t == "float64") { double x; std::memcpy (&x, p, 8); v = x; p += 8; }
                    else { float x; std::memcpy (&x, p, 4); v = x; p += 4; }
                    return v;
                };
                juce::ignoreUnused (typeSize);

                auto m = std::make_shared<Mesh>();
                if (ascii)
                {
                    auto tokens = juce::StringArray::fromTokens (juce::String (body, (size_t) (c + size - body)), " \t\r\n", "");
                    tokens.removeEmptyStrings();
                    int ti = 0;
                    for (int v = 0; v < nVert; ++v)
                    {
                        float xyz[3] = {};
                        for (auto& p : vprops)
                        {
                            const float val = tokens[ti++].getFloatValue();
                            if (p.name == "x") xyz[0] = val; else if (p.name == "y") xyz[1] = val; else if (p.name == "z") xyz[2] = val;
                        }
                        m->positions.insert (m->positions.end(), { xyz[0], xyz[1], xyz[2] });
                    }
                    for (int fi = 0; fi < nFace; ++fi)
                        for (auto& p : fprops)
                        {
                            if (! p.list) { ++ti; continue; }
                            const int cnt = tokens[ti++].getIntValue();
                            std::vector<uint32_t> face;
                            for (int k = 0; k < cnt; ++k) face.push_back ((uint32_t) tokens[ti++].getIntValue());
                            if (p.name == "vertex_indices" || p.name == "vertex_index")
                                for (size_t k = 1; k + 1 < face.size(); ++k) m->indices.insert (m->indices.end(), { face[0], face[k], face[k + 1] });
                        }
                }
                else
                {
                    const uint8_t* p = (const uint8_t*) body;
                    const uint8_t* end = (const uint8_t*) c + size;
                    for (int v = 0; v < nVert && p < end; ++v)
                    {
                        float xyz[3] = {};
                        for (auto& pr : vprops)
                        {
                            const auto val = (float) readBin (p, pr.type);
                            if (pr.name == "x") xyz[0] = val; else if (pr.name == "y") xyz[1] = val; else if (pr.name == "z") xyz[2] = val;
                        }
                        m->positions.insert (m->positions.end(), { xyz[0], xyz[1], xyz[2] });
                    }
                    for (int fi = 0; fi < nFace && p < end; ++fi)
                        for (auto& pr : fprops)
                        {
                            if (! pr.list) { readBin (p, pr.type); continue; }
                            const int cnt = (int) readBin (p, pr.countType);
                            std::vector<uint32_t> face;
                            for (int k = 0; k < cnt && p < end; ++k) face.push_back ((uint32_t) readBin (p, pr.itemType));
                            if (pr.name == "vertex_indices" || pr.name == "vertex_index")
                                for (size_t k = 1; k + 1 < face.size(); ++k) m->indices.insert (m->indices.end(), { face[0], face[k], face[k + 1] });
                        }
                }
                const auto nv = (uint32_t) (m->positions.size() / 3);
                for (auto i : m->indices)
                    if (i >= nv) { error = "PLY: bad index"; return {}; }
                if (m->indices.empty()) { error = "PLY has no faces"; return {}; }
                return m;
            }

            //----------------------------------------------------------------------------------------------------------
            // glTF 2.0: Szene durchlaufen, Knoten-Transformationen anwenden, alle Dreiecks-Primitive sammeln.
            struct Gltf
            {
                juce::var json;
                std::vector<juce::MemoryBlock> buffers;

                const uint8_t* accessorData (int index, int& count, int& comps, int& compType, int& stride) const
                {
                    auto acc = json["accessors"][index];
                    if (acc.isVoid()) return nullptr;
                    count = acc["count"];
                    compType = acc["componentType"];
                    const juce::String type = acc["type"].toString();
                    comps = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
                    if (! acc.hasProperty ("bufferView")) return nullptr;
                    auto bv = json["bufferViews"][(int) acc["bufferView"]];
                    const int buffer = bv["buffer"];
                    const int64_t offset = (int64_t) (int) bv.getProperty ("byteOffset", 0) + (int64_t) (int) acc.getProperty ("byteOffset", 0);
                    const int compSize = (compType == 5126 || compType == 5125) ? 4 : (compType == 5123 || compType == 5122) ? 2 : 1;
                    stride = bv.getProperty ("byteStride", 0);
                    if (stride == 0) stride = comps * compSize;
                    if (buffer < 0 || buffer >= (int) buffers.size()) return nullptr;
                    const auto& b = buffers[(size_t) buffer];
                    if (offset + (int64_t) (count - 1) * stride + comps * compSize > (int64_t) b.getSize()) return nullptr;
                    return (const uint8_t*) b.getData() + offset;
                }

                static double readComp (const uint8_t* p, int type)
                {
                    switch (type)
                    {
                        case 5126: { float f; std::memcpy (&f, p, 4); return f; }
                        case 5125: { uint32_t v; std::memcpy (&v, p, 4); return v; }
                        case 5123: { uint16_t v; std::memcpy (&v, p, 2); return v; }
                        case 5122: { int16_t v; std::memcpy (&v, p, 2); return v; }
                        case 5121: return *p;
                        case 5120: return (int8_t) *p;
                        default: return 0;
                    }
                }
            };

            void mul (const double* a, const double* b, double* out)
            {
                double r[16];
                for (int c = 0; c < 4; ++c)
                    for (int rr = 0; rr < 4; ++rr)
                    {
                        double v = 0;
                        for (int k = 0; k < 4; ++k) v += a[k * 4 + rr] * b[c * 4 + k];
                        r[c * 4 + rr] = v;
                    }
                std::memcpy (out, r, sizeof (r));
            }

            void nodeMatrix (const juce::var& node, double* m)
            {
                for (int i = 0; i < 16; ++i) m[i] = (i % 5 == 0) ? 1 : 0;
                if (auto* arr = node["matrix"].getArray(); arr != nullptr && arr->size() == 16)
                {
                    for (int i = 0; i < 16; ++i) m[i] = (*arr)[i];
                    return;
                }
                double t[3] = { 0, 0, 0 }, s[3] = { 1, 1, 1 }, q[4] = { 0, 0, 0, 1 };
                if (auto* a = node["translation"].getArray(); a != nullptr && a->size() == 3) for (int i = 0; i < 3; ++i) t[i] = (*a)[i];
                if (auto* a = node["scale"].getArray(); a != nullptr && a->size() == 3) for (int i = 0; i < 3; ++i) s[i] = (*a)[i];
                if (auto* a = node["rotation"].getArray(); a != nullptr && a->size() == 4) for (int i = 0; i < 4; ++i) q[i] = (*a)[i];
                const double x = q[0], y = q[1], z = q[2], w = q[3];
                const double r[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w),
                                      2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                                      2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) };
                for (int c = 0; c < 3; ++c)
                    for (int rr = 0; rr < 3; ++rr)
                        m[c * 4 + rr] = r[c * 3 + rr] * s[c];
                m[12] = t[0]; m[13] = t[1]; m[14] = t[2];
            }

            void addMesh (const Gltf& g, int meshIndex, const double* world, Mesh& out)
            {
                auto prims = g.json["meshes"][meshIndex]["primitives"];
                if (auto* arr = prims.getArray())
                    for (auto& prim : *arr)
                    {
                        const int mode = prim.getProperty ("mode", 4);
                        if (mode != 4) continue;
                        auto attrs = prim["attributes"];
                        if (! attrs.hasProperty ("POSITION")) continue;
                        int count, comps, ct, stride;
                        const uint8_t* pos = g.accessorData ((int) attrs["POSITION"], count, comps, ct, stride);
                        if (pos == nullptr || comps != 3) continue;
                        const auto base = (uint32_t) out.numVertices();
                        for (int i = 0; i < count; ++i)
                        {
                            const uint8_t* p = pos + (size_t) i * (size_t) stride;
                            const double x = Gltf::readComp (p, ct), y = Gltf::readComp (p + 4, ct), z = Gltf::readComp (p + 8, ct);
                            out.positions.push_back ((float) (world[0] * x + world[4] * y + world[8] * z + world[12]));
                            out.positions.push_back ((float) (world[1] * x + world[5] * y + world[9] * z + world[13]));
                            out.positions.push_back ((float) (world[2] * x + world[6] * y + world[10] * z + world[14]));
                        }
                        if (prim.hasProperty ("indices"))
                        {
                            int ic, icomps, ict, istride;
                            const uint8_t* idx = g.accessorData ((int) prim["indices"], ic, icomps, ict, istride);
                            if (idx == nullptr) continue;
                            for (int i = 0; i + 2 < ic; i += 3)
                                for (int k = 0; k < 3; ++k)
                                {
                                    const auto v = (uint32_t) Gltf::readComp (idx + (size_t) (i + k) * (size_t) istride, ict);
                                    out.indices.push_back (base + std::min (v, (uint32_t) count - 1));
                                }
                        }
                        else
                            for (int i = 0; i + 2 < count; i += 3)
                                out.indices.insert (out.indices.end(), { base + (uint32_t) i, base + (uint32_t) i + 1, base + (uint32_t) i + 2 });
                    }
            }

            void walk (const Gltf& g, int nodeIndex, const double* parent, Mesh& out, int depth)
            {
                if (depth > 64) return;
                auto node = g.json["nodes"][nodeIndex];
                double local[16], world[16];
                nodeMatrix (node, local);
                mul (parent, local, world);
                if (node.hasProperty ("mesh"))
                    addMesh (g, (int) node["mesh"], world, out);
                if (auto* kids = node["children"].getArray())
                    for (auto& k : *kids)
                        walk (g, (int) k, world, out, depth + 1);
            }

            std::shared_ptr<Mesh> loadGltf (const juce::File& f, juce::String& error)
            {
                Gltf g;
                juce::MemoryBlock data;
                f.loadFileAsData (data);
                const auto* b = (const uint8_t*) data.getData();
                if (data.getSize() >= 20 && std::memcmp (b, "glTF", 4) == 0)
                {
                    // GLB: Kopf (12) + Blöcke JSON / BIN
                    size_t off = 12;
                    while (off + 8 <= data.getSize())
                    {
                        uint32_t len, type;
                        std::memcpy (&len, b + off, 4);
                        std::memcpy (&type, b + off + 4, 4);
                        if (off + 8 + len > data.getSize()) break;
                        if (type == 0x4E4F534A)
                            g.json = juce::JSON::parse (juce::String::fromUTF8 ((const char*) b + off + 8, (int) len));
                        else if (type == 0x004E4942 && g.buffers.empty())
                            g.buffers.emplace_back (b + off + 8, len);
                        off += 8 + len;
                    }
                }
                else
                    g.json = juce::JSON::parse (data.toString());

                if (! g.json.isObject()) { error = "glTF: invalid JSON"; return {}; }
                if (auto* bufs = g.json["buffers"].getArray())
                    for (int i = 0; i < bufs->size(); ++i)
                    {
                        const juce::String uri = (*bufs)[i]["uri"].toString();
                        if (uri.isEmpty()) { if ((int) g.buffers.size() <= i) g.buffers.emplace_back(); continue; }
                        juce::MemoryBlock mb;
                        if (uri.startsWith ("data:"))
                        {
                            juce::MemoryOutputStream out (mb, false);
                            juce::Base64::convertFromBase64 (out, uri.fromFirstOccurrenceOf (",", false, false));
                        }
                        else
                            f.getSiblingFile (juce::URL::removeEscapeChars (uri)).loadFileAsData (mb);
                        if ((int) g.buffers.size() > i) g.buffers[(size_t) i] = mb;
                        else g.buffers.push_back (mb);
                    }

                auto m = std::make_shared<Mesh>();
                const double identity[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
                const int sceneIndex = g.json.getProperty ("scene", 0);
                auto roots = g.json["scenes"][sceneIndex]["nodes"];
                if (auto* r = roots.getArray())
                    for (auto& n : *r) walk (g, (int) n, identity, *m, 0);
                else if (auto* nodes = g.json["nodes"].getArray())
                    for (int i = 0; i < nodes->size(); ++i) walk (g, i, identity, *m, 0);
                if (m->indices.empty())
                    if (auto* meshes = g.json["meshes"].getArray())
                        for (int i = 0; i < meshes->size(); ++i) addMesh (g, i, identity, *m);
                if (m->indices.empty()) { error = "glTF has no triangle meshes"; return {}; }
                return m;
            }
        }

        bool isModelFile (const juce::File& f)
        {
            const auto e = f.getFileExtension().toLowerCase();
            return e == ".obj" || e == ".stl" || e == ".ply" || e == ".glb" || e == ".gltf";
        }

        std::shared_ptr<Mesh> load (const juce::File& f, juce::String& error)
        {
            if (! f.existsAsFile()) { error = "File not found"; return {}; }
            const auto e = f.getFileExtension().toLowerCase();
            std::shared_ptr<Mesh> m;
            if (e == ".obj") m = loadObj (f, error);
            else if (e == ".stl") m = loadStl (f, error);
            else if (e == ".ply") m = loadPly (f, error);
            else if (e == ".glb" || e == ".gltf") m = loadGltf (f, error);
            else error = "Unsupported model format (OBJ, STL, PLY, GLB, GLTF)";
            if (m == nullptr) return {};
            if (m->numTriangles() > 4000000) { error = "Model too large (> 4M triangles)"; return {}; }
            m->name = f.getFileNameWithoutExtension();
            m->normalise();
            return m;
        }

        std::shared_ptr<Mesh> builtIn (int which)
        {
            auto m = std::make_shared<Mesh>();
            // Torusknoten (p,q) mit Rohr – glatte, schön spiegelnde Form
            const int p = which == 1 ? 3 : 2, q = which == 1 ? 7 : 5;
            const int segs = 1400, ring = 96;
            const float tubeR = which == 1 ? 0.11f : 0.16f;
            auto centre = [p, q] (float t)
            {
                const float r = 0.62f + 0.28f * std::cos ((float) q * t);
                return Vec3 { r * std::cos ((float) p * t), r * std::sin ((float) p * t), 0.28f * std::sin ((float) q * t) };
            };
            for (int i = 0; i < segs; ++i)
            {
                const float t = (float) i / segs * 6.2831853f;
                const Vec3 c = centre (t), c2 = centre (t + 0.001f);
                const Vec3 tang = normalize (c2 - c);
                Vec3 n0 = normalize (cross (tang, Vec3 { 0, 0, 1 }));
                const Vec3 b0 = cross (tang, n0);
                for (int j = 0; j < ring; ++j)
                {
                    const float a = (float) j / ring * 6.2831853f;
                    const Vec3 dir = n0 * std::cos (a) + b0 * std::sin (a);
                    const Vec3 pos = c + dir * tubeR;
                    m->positions.insert (m->positions.end(), { pos.x, pos.y, pos.z });
                    m->normals.insert (m->normals.end(), { dir.x, dir.y, dir.z });
                }
            }
            for (int i = 0; i < segs; ++i)
                for (int j = 0; j < ring; ++j)
                {
                    const uint32_t a = (uint32_t) (i * ring + j), b = (uint32_t) (((i + 1) % segs) * ring + j);
                    const uint32_t c = (uint32_t) (i * ring + (j + 1) % ring), d = (uint32_t) (((i + 1) % segs) * ring + (j + 1) % ring);
                    m->indices.insert (m->indices.end(), { a, b, c, c, b, d });
                }
            m->name = "Knot";
            m->normalise();
            return m;
        }
    }
}
