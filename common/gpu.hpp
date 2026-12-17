#pragma once

#include <string>
#include <sstream>
#include <vector>
#include <map>

#include <GL/glew.h>

#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include<common/shader.hpp>
#include<common/objloader.hpp>
#include<common/visible_object.hpp>
#include<common/control.hpp>
#include<common/light.hpp>
#include<common/effects/fume.hpp>



// Compact std430-aligned triangle buffers split into hot traversal geometry (48 B)
// and cold shading attributes (32 B) so BVH traversal never fetches UVs/material IDs.
struct alignas(16) TriangleGeomData {
	glm::vec3 v0; float _pad0 = 0.0f;
	glm::vec3 e1; float _pad1 = 0.0f; // v1 - v0
	glm::vec3 e2; float _pad2 = 0.0f; // v2 - v0
};
static_assert(sizeof(TriangleGeomData) == 48, "TriangleGeomData must be 48 bytes for std430");

struct alignas(8) TriangleAttrData {
	glm::vec2 uv0;
	glm::vec2 uv1;
	glm::vec2 uv2;
	int material_id = 0;
	int _pad = 0;
};
static_assert(sizeof(TriangleAttrData) == 32, "TriangleAttrData must be 32 bytes for std430");

// Delete after Assimp finish
class GPU {

private:
	size_t uploaded_texture_size = 0;
	GLuint triGeomBuffer   = 0;
	GLuint triAttrBuffer   = 0;
	GLuint materialsBuffer = 0;
	GLuint texturesBuffer  = 0;
	GLuint lightsBuffer    = 0;
	GLuint bvhBuffer       = 0;
	Shader texture_shader, compute_shader;
	GLuint compute_texture;
	void LoadShaders();
	void RebuildBVH();
	void SendStorageBuffers()const;
	void SendTextureBuffer()const;
	void SendUniforms()const;
	std::vector<glm::vec4> Padded(const std::vector<glm::vec3>& s)const;
	std::vector<glm::ivec4> Padded(const std::vector<glm::ivec3>& s)const;
	std::vector<glm::mat3x4> Padded(const std::vector<glm::mat3>& s)const;
	std::vector<uint32_t> Padded(const std::vector<Material>& s)const;
	std::vector<uint32_t> Padded(const std::vector<Light>& s)const;
public:
	VisibleObject* obj = NULL;
	GPU();
	void Send();
	void Dispatch();
	int GetTriangleNum()const;
};

// Not yet !
/*
#include <assimp/Importer.hpp>      // C++ importer interface
#include <assimp/scene.h>           // Output data structure
#include <assimp/postprocess.h>     // Post processing flags

#include <SOIL.h>

struct Vertex
{
	glm::vec3 position;
	glm::vec3 normal;
	glm::vec2 uv;
};

struct Texture
{
	GLuint id;
	std::string type;
	aiString path;
};

class Mesh
{
private:
	GLuint VAO = 0, VBO = 0, EBO = 0;
	std::vector<Vertex> vertices;
	std::vector<GLuint> indices;
	std::vector<Texture> textures;
public:
	Mesh(std::vector<Vertex> vertices, std::vector<GLuint> indices, std::vector<Texture> textures) {
		this->vertices = vertices;
		this->indices = indices;
		this->textures = textures;
	};
	void Set();
	void Draw(Shader shader);
};

class Model
{
private:
	std::vector<Mesh> meshes;
	std::string directory;
	std::vector<Texture> textures_loaded;

	void loadModel(std::string path);
	void processNode(aiNode* node, const aiScene* scene);
	Mesh processMesh(aiMesh* mesh, const aiScene* scene);
	std::vector<Texture> loadMaterialTextures(aiMaterial* mat, aiTextureType type, std::string typeName);
public:
	Model() {};
	Model(GLchar* path) {
		this->loadModel(path);
	}
	void Set() {
		for (GLuint i = 0; i < this->meshes.size(); i++)
			this->meshes[i].Set();
	}
	void Draw(Shader shader) {
		for (GLuint i = 0; i < this->meshes.size(); i++)
			this->meshes[i].Draw(shader);
	}
};

GLuint TextureFromFile(const char* path, std::string directory);
*/