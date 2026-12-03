#include "stringra/assets/Importer.h"

#include "stringra/core/Path.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace stringra::assets {

namespace {

struct ObjVertexKey {
    int position = 0;
    int uv       = 0;
    int normal   = 0;

    bool operator<(const ObjVertexKey& o) const {
        if (position != o.position) return position < o.position;
        if (uv != o.uv) return uv < o.uv;
        return normal < o.normal;
    }
};

int ResolveObjIndex(int index, int count) {
    if (index > 0) return index - 1;
    if (index < 0) return count + index;
    return -1;
}

// 最小 OBJ 解析器（Linux/无 Assimp 时的回退；支持 v / vt / vn / f）。
Result<MeshAsset> ImportObj(std::string_view absolutePath) {
    const std::string path(absolutePath);
    std::ifstream file(path);
    if (!file) {
        return MakeError(ErrorCode::NotFound, "mesh file does not exist", path);
    }

    std::vector<float> positions;  // xyz
    std::vector<float> uvs;        // uv
    std::vector<float> normals;    // xyz
    std::vector<unsigned> indices;
    std::map<ObjVertexKey, std::uint32_t> vertexMap;
    std::vector<MeshVertex> vertices;

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream stream(line);
        std::string tag;
        stream >> tag;
        if (tag == "v") {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            stream >> x >> y >> z;
            positions.push_back(x);
            positions.push_back(y);
            positions.push_back(z);
        } else if (tag == "vt") {
            float u = 0.0f, v = 0.0f;
            stream >> u >> v;
            uvs.push_back(u);
            uvs.push_back(v);
        } else if (tag == "vn") {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            stream >> x >> y >> z;
            normals.push_back(x);
            normals.push_back(y);
            normals.push_back(z);
        } else if (tag == "f") {
            std::vector<ObjVertexKey> corners;
            std::string token;
            while (stream >> token) {
                ObjVertexKey key;
                // 保留空字段："v//vn" → {"v", "", "vn"}。
                std::vector<std::string> fields;
                std::size_t start = 0;
                while (true) {
                    const std::size_t slash = token.find('/', start);
                    if (slash == std::string::npos) {
                        fields.push_back(token.substr(start));
                        break;
                    }
                    fields.push_back(token.substr(start, slash - start));
                    start = slash + 1;
                }
                size_t cursor = 0;
                if (cursor < fields.size() && !fields[cursor].empty()) {
                    key.position = ResolveObjIndex(
                        std::stoi(fields[cursor]),
                        static_cast<int>(positions.size() / 3));
                }
                ++cursor;
                if (cursor < fields.size() && !fields[cursor].empty()) {
                    key.uv = ResolveObjIndex(std::stoi(fields[cursor]),
                                             static_cast<int>(uvs.size() / 2));
                }
                ++cursor;
                if (cursor < fields.size() && !fields[cursor].empty()) {
                    key.normal = ResolveObjIndex(std::stoi(fields[cursor]),
                                                 static_cast<int>(normals.size() / 3));
                }
                corners.push_back(key);
            }
            if (corners.size() < 3) continue;

            // 扇形三角化。
            for (std::size_t i = 2; i < corners.size(); ++i) {
                for (const ObjVertexKey& key :
                     {corners[0], corners[i - 1], corners[i]}) {
                    if (key.position < 0 ||
                        static_cast<std::size_t>(key.position * 3 + 2) >= positions.size()) {
                        return MakeError(ErrorCode::ParseError,
                                         "OBJ face references invalid vertex", path);
                    }
                    auto found = vertexMap.find(key);
                    if (found != vertexMap.end()) {
                        indices.push_back(found->second);
                        continue;
                    }

                    MeshVertex vertex;
                    vertex.position[0] = positions[key.position * 3 + 0];
                    vertex.position[1] = positions[key.position * 3 + 1];
                    vertex.position[2] = positions[key.position * 3 + 2];
                    if (key.normal >= 0 &&
                        static_cast<std::size_t>(key.normal * 3 + 2) < normals.size()) {
                        vertex.normal[0] = normals[key.normal * 3 + 0];
                        vertex.normal[1] = normals[key.normal * 3 + 1];
                        vertex.normal[2] = normals[key.normal * 3 + 2];
                    }
                    if (key.uv >= 0 &&
                        static_cast<std::size_t>(key.uv * 2 + 1) < uvs.size()) {
                        vertex.uv[0] = uvs[key.uv * 2 + 0];
                        vertex.uv[1] = 1.0f - uvs[key.uv * 2 + 1];  // OBJ 原点在左下
                    }
                    const std::uint32_t index =
                        static_cast<std::uint32_t>(vertices.size());
                    vertices.push_back(vertex);
                    vertexMap[key] = index;
                    indices.push_back(index);
                }
            }
        }
    }

    if (vertices.empty() || indices.empty()) {
        return MakeError(ErrorCode::ParseError, "OBJ contains no triangle faces", path);
    }

    // 缺失法线时按面法线累加。
    std::vector<float> accumulated(vertices.size() * 3, 0.0f);
    bool needsNormals = false;
    for (const MeshVertex& vertex : vertices) {
        if (vertex.normal[0] == 0.0f && vertex.normal[1] == 0.0f &&
            vertex.normal[2] == 0.0f) {
            needsNormals = true;
            break;
        }
    }
    if (needsNormals) {
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            const MeshVertex& a = vertices[indices[i + 0]];
            const MeshVertex& b = vertices[indices[i + 1]];
            const MeshVertex& c = vertices[indices[i + 2]];
            const float ab[3] = {b.position[0] - a.position[0],
                                 b.position[1] - a.position[1],
                                 b.position[2] - a.position[2]};
            const float ac[3] = {c.position[0] - a.position[0],
                                 c.position[1] - a.position[1],
                                 c.position[2] - a.position[2]};
            const float n[3] = {ab[1] * ac[2] - ab[2] * ac[1],
                                ab[2] * ac[0] - ab[0] * ac[2],
                                ab[0] * ac[1] - ab[1] * ac[0]};
            for (int k = 0; k < 3; ++k) {
                const std::uint32_t index = indices[i + static_cast<std::size_t>(k)];
                accumulated[index * 3 + 0] += n[0];
                accumulated[index * 3 + 1] += n[1];
                accumulated[index * 3 + 2] += n[2];
            }
        }
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            MeshVertex& vertex = vertices[i];
            if (vertex.normal[0] != 0.0f || vertex.normal[1] != 0.0f ||
                vertex.normal[2] != 0.0f) {
                continue;
            }
            const float length = std::sqrt(accumulated[i * 3 + 0] * accumulated[i * 3 + 0] +
                                           accumulated[i * 3 + 1] * accumulated[i * 3 + 1] +
                                           accumulated[i * 3 + 2] * accumulated[i * 3 + 2]);
            if (length > 1e-6f) {
                vertex.normal[0] = accumulated[i * 3 + 0] / length;
                vertex.normal[1] = accumulated[i * 3 + 1] / length;
                vertex.normal[2] = accumulated[i * 3 + 2] / length;
            } else {
                vertex.normal[1] = 1.0f;
            }
        }
    }

    MeshAsset mesh;
    mesh.name = GetFileStem(path);
    mesh.vertices = std::move(vertices);
    mesh.indices  = std::move(indices);
    mesh.submeshes.push_back(MeshSubmesh{0,
                                         static_cast<std::uint32_t>(mesh.indices.size()),
                                         {}});
    return mesh;
}

} // namespace

Result<MeshAsset> ImportMesh(std::string_view absolutePath) {
    const std::string path(absolutePath);
    const std::string ext  = GetExtensionLower(path);

#if defined(STRINGRA_HAS_ASSIMP)
    (void)ext;
    // Assimp 支持 glTF/GLB/OBJ；优先使用。
    return ImportMeshWithAssimp(path);
#else
    if (ext == ".obj") {
        return ImportObj(path);
    }
    return MakeError(ErrorCode::Unsupported,
                     "mesh importer unavailable (Assimp disabled); only OBJ is supported",
                     path);
#endif
}

} // namespace stringra::assets
