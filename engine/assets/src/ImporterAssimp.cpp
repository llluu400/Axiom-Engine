#include "stringra/assets/Importer.h"

#include "stringra/core/Path.h"

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <cmath>
#include <string>

namespace stringra::assets {

Result<MeshAsset> ImportMeshWithAssimp(std::string_view absolutePath) {
    const std::string path(absolutePath);

    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(
        path, aiProcess_Triangulate | aiProcess_JoinIdenticalVertices |
                  aiProcess_GenSmoothNormals | aiProcess_ImproveCacheLocality |
                  aiProcess_PreTransformVertices);
    if (scene == nullptr || scene->mRootNode == nullptr) {
        return MakeError(ErrorCode::ParseError,
                         "Assimp import failed: " + std::string(importer.GetErrorString()),
                         path);
    }
    if (scene->mNumMeshes == 0) {
        return MakeError(ErrorCode::ParseError, "mesh file contains no meshes", path);
    }

    MeshAsset mesh;
    mesh.name = GetFileStem(path);

    for (unsigned meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
        const aiMesh* source = scene->mMeshes[meshIndex];
        if (source == nullptr || source->mNumVertices == 0) continue;

        const std::uint32_t firstIndex =
            static_cast<std::uint32_t>(mesh.indices.size());
        const std::uint32_t baseVertex =
            static_cast<std::uint32_t>(mesh.vertices.size());

        for (unsigned i = 0; i < source->mNumVertices; ++i) {
            MeshVertex vertex;
            vertex.position[0] = source->mVertices[i].x;
            vertex.position[1] = source->mVertices[i].y;
            vertex.position[2] = source->mVertices[i].z;

            if (source->HasNormals()) {
                vertex.normal[0] = source->mNormals[i].x;
                vertex.normal[1] = source->mNormals[i].y;
                vertex.normal[2] = source->mNormals[i].z;
            }
            if (source->HasTextureCoords(0)) {
                vertex.uv[0] = source->mTextureCoords[0][i].x;
                vertex.uv[1] = 1.0f - source->mTextureCoords[0][i].y;
            }
            mesh.vertices.push_back(vertex);
        }

        for (unsigned face = 0; face < source->mNumFaces; ++face) {
            const aiFace& triangle = source->mFaces[face];
            if (triangle.mNumIndices != 3) continue;  // aiProcess_Triangulate 保证为 3
            for (unsigned k = 0; k < 3; ++k) {
                mesh.indices.push_back(baseVertex + triangle.mIndices[k]);
            }
        }

        MeshSubmesh submesh;
        submesh.firstIndex = firstIndex;
        submesh.indexCount =
            static_cast<std::uint32_t>(mesh.indices.size()) - firstIndex;
        if (source->mMaterialIndex < scene->mNumMaterials) {
            const aiMaterial* material = scene->mMaterials[source->mMaterialIndex];
            if (material != nullptr && material->GetName().C_Str() != nullptr) {
                submesh.materialName = material->GetName().C_Str();
            }
        }
        mesh.submeshes.push_back(std::move(submesh));
    }

    if (!mesh.IsValid()) {
        return MakeError(ErrorCode::ParseError, "Assimp produced empty mesh", path);
    }
    return mesh;
}

} // namespace stringra::assets
