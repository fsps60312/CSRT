#pragma once

#include <common/gpu.hpp>
#include<common/pod/pod.hpp>
#include<common/block/blocks.hpp>


GPU::GPU(){
	LoadShaders();
	//Material::GetTextureInfo("Picture/Block/Copper.png");
	{
		obj = new VisibleObject();
		auto pod = new pod::Pod();
		obj->children.insert(pod);
		obj->children.insert(block::Blocks::instance);
		obj->children.insert(effects::Fume::fumes_parent);
		obj->children.insert(effects::Gravel::gravels_parent);
		{
			std::vector<glm::vec3> vertices;
			std::vector<glm::vec2> uvs;
			std::vector<glm::vec3> normals;
			std::vector<glm::ivec3>vertex_ids, uv_ids, normal_ids;
			loadOBJ("models/gas_station/GasStation.obj", vertices, vertex_ids, uvs, uv_ids, normals, normal_ids);
			std::vector<Triangle>triangles;
			for (int i = 0; i < (int)vertex_ids.size(); i++)
				triangles.push_back(Triangle(glm::mat3(
					vertices[vertex_ids[i].x],
					vertices[vertex_ids[i].y],
					vertices[vertex_ids[i].z]
				)));
			std::clog << triangles.size() << " triangles loaded." << std::endl;
			auto o = new VisibleObject(triangles);
			o->Translate(glm::dvec3(0, -4 * constants::block_height, -1.5 * constants::block_depth));
			o->Rotate(glm::dvec3(0, 1, 0), PI / 2);
			obj->children.insert(o);
		}
		/*if (obj->children.size() > 1)for (int i = 0; i < (int)obj->children.size(); i++) {
			const float dx = 3, dz = -3;
			obj->children[i]->Translate(glm::vec3(-dx + 2 * dx * i / (obj->children.size() - 1), 0, dz));
		}*/
		//std::clog << "verify result  = " << root->Verify() << std::endl;

		// Identify a vertex Buffer Object
		//glGenBuffers(1, &materialBuffer);
		glGenBuffers(1, &trianglesBuffer);
		glGenBuffers(1, &materialsBuffer);
		glGenBuffers(1, &texturesBuffer);
		glGenBuffers(1, &lightsBuffer);
		glGenBuffers(1, &bvhNodeBuffer);
		glGenBuffers(1, &bvhAabbBuffer);
		glGenBuffers(1, &bvhRangeBuffer);
	}
	std::clog << "sizeof(Triangle) = " << sizeof(Triangle) << std::endl;
	std::clog << "sizeof(glm::mat3) = " << sizeof(glm::mat3) << std::endl;
}

void GPU::Dispatch() {
	// --------------------
	// Compute Shading
	// --------------------
	{
		// make sure writing to image has finished before read
		glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
		gl_check_error();
		glBindImageTexture(0, compute_texture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
		gl_check_error();
		compute_shader.Use(
			(SCREEN_WIDTH + WORK_GROUP_SIZE_X - 1) / WORK_GROUP_SIZE_X,
			(SCREEN_HEIGHT + WORK_GROUP_SIZE_Y - 1) / WORK_GROUP_SIZE_Y,
			1
		);

		compute_shader.Disable();

		environment::DrawSubWindow(0, 0, SCREEN_WIDTH * SCREEN_SCALE_X, SCREEN_HEIGHT * SCREEN_SCALE_Y, texture_shader, compute_texture);
	}
}

void GPU::LoadShaders() {
	// --------------------
	// Load Texture Shader
	// --------------------
	// Load Shader & Get a handle for uniform
	texture_shader.Load("MyTextureVertexShader.glsl", "MyTextureFragmentShader.glsl", 1);

	// --------------------
	// Load Compute Shader
	// --------------------
	// Load Shader & Get a handle for uniform
	compute_shader.Load("MyComputeShader.glsl");

	// Identify Texture
	glGenTextures(1, &compute_texture); gl_check_error();

	glActiveTexture(GL_TEXTURE0); gl_check_error();
	glBindTexture(GL_TEXTURE_RECTANGLE, compute_texture); gl_check_error();

	// filtering
	glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MAG_FILTER, GL_NEAREST); gl_check_error();
	glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MIN_FILTER, GL_NEAREST); gl_check_error();

	glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA16F, SCREEN_WIDTH, SCREEN_HEIGHT, 0, GL_RGBA, GL_FLOAT, NULL); gl_check_error();
}

int GPU::GetTriangleNum()const { return (int)BVHNode::glob_triangles.size(); }

void GPU::RebuildBVH() {
	BVHNode::ClearVectors();
	obj->Build(glm::dmat4(1.0));
	BVHNode::Build();
#ifndef NDEBUG
	if (!BVHNode::glob_triangles.empty()) {
		int max_depth = 0;
		const int v = BVHNode::Verify(1, 1, max_depth);
		assert(v + 1 == (int)BVHNode::glob_bvh_nodes.size());
	}
#endif
}
void GPU::SendTextureBuffer() const {
	const std::vector<glm::vec4>& textures = Material::glob_textures;

	glBindBuffer(GL_SHADER_STORAGE_BUFFER, texturesBuffer); gl_check_error();
	glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::vec4) * textures.size(), textures.data(), GL_STATIC_DRAW); gl_check_error();

	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, texturesBuffer); gl_check_error();
}
void GPU::SendStorageBuffers() const {
	{
		const std::vector<Triangle>& triangles = BVHNode::glob_triangles;
		const std::vector<Material>& materials = Material::glob_materials;
		const std::vector<glm::ivec3>& nodes = BVHNode::glob_bvh_nodes;
		const std::vector<AABB>& aabbs = BVHNode::glob_bvh_aabbs;
		const std::vector<glm::ivec2>& ranges = BVHNode::glob_tri_ranges;

		const GLenum dynamic_usage = GL_STREAM_DRAW;

		const auto padded_triangles = Padded(triangles);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, trianglesBuffer); gl_check_error();
		glBufferData(GL_SHADER_STORAGE_BUFFER, 4U * padded_triangles.size(), padded_triangles.data(), dynamic_usage); gl_check_error();

		const auto padded_materials = Padded(materials);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, materialsBuffer); gl_check_error();
		glBufferData(GL_SHADER_STORAGE_BUFFER, 4U * padded_materials.size(), padded_materials.data(), dynamic_usage); gl_check_error();

		const auto padded_lights = Padded(Light::glob_lights);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, lightsBuffer); gl_check_error();
		glBufferData(GL_SHADER_STORAGE_BUFFER, 4U * padded_lights.size(), padded_lights.data(), dynamic_usage); gl_check_error();

		const auto padded_nodes = Padded(nodes);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, bvhNodeBuffer); gl_check_error();
		glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::ivec4) * padded_nodes.size(), padded_nodes.data(), dynamic_usage); gl_check_error();

		const auto padded_aabbs = Padded(aabbs);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, bvhAabbBuffer); gl_check_error();
		glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::mat2x4) * padded_aabbs.size(), padded_aabbs.data(), dynamic_usage); gl_check_error();

		glBindBuffer(GL_SHADER_STORAGE_BUFFER, bvhRangeBuffer); gl_check_error();
		glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::ivec2) * ranges.size(), ranges.data(), dynamic_usage); gl_check_error();
	}
	// 1st buffer : materials

	// 2nd buffer : vertices
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, trianglesBuffer); gl_check_error();
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, materialsBuffer); gl_check_error();
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, lightsBuffer); gl_check_error();
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, bvhNodeBuffer); gl_check_error();
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, bvhAabbBuffer); gl_check_error();
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, bvhRangeBuffer); gl_check_error();
}

void GPU::SendUniforms()const {
	compute_shader.Use();
	const glm::dvec3& camera_position = camera::GetPosition();
	const glm::dvec3& camera_direction = camera::GetDirection();
	const glm::dvec3& camera_up = camera::GetUp();
	glUniform3f(compute_shader.GetVariable("eye"), camera_position.x, camera_position.y, camera_position.z); gl_check_error();
	glUniform3f(compute_shader.GetVariable("view"), camera_direction.x, camera_direction.y, camera_direction.z); gl_check_error();
	glUniform3f(compute_shader.GetVariable("up"), camera_up.x, camera_up.y, camera_up.z); gl_check_error();
	glUniform1f(compute_shader.GetVariable("fov"), camera::GetFoV()); gl_check_error();
	glUniform1i(compute_shader.GetVariable("tri_num"), GetTriangleNum()); gl_check_error();
	glUniform1ui(compute_shader.GetVariable("initial_random_seed"), mylib::Rand::NextUint()); gl_check_error();
}

void GPU::Send(){
	RebuildBVH();
	SendStorageBuffers();
	if (Material::glob_textures.size() != uploaded_texture_size) {
		SendTextureBuffer();
		uploaded_texture_size = Material::glob_textures.size();
	}
	SendUniforms();
}

std::vector<glm::vec4> GPU::Padded(const std::vector<glm::vec3>&s)const {
	std::vector<glm::vec4>ret;
	ret.reserve(s.size());
	for (const auto& v : s)ret.emplace_back(v, 0.0f);
	return ret;
}
std::vector<glm::ivec4> GPU::Padded(const std::vector<glm::ivec3>&s)const {
	std::vector<glm::ivec4>ret;
	ret.reserve(s.size());
	for (const auto& v : s)ret.emplace_back(v, 0);
	return ret;
}
std::vector<glm::mat2x4> GPU::Padded(const std::vector<AABB>&s)const {
	std::vector<glm::mat2x4>ret;
	ret.reserve(s.size());
	for (const auto& aabb : s)ret.emplace_back(glm::vec4(aabb.GetMn(), 0.0f), glm::vec4(aabb.GetMx(), 0.0f));
	return ret;
}
std::vector<glm::mat3x4> GPU::Padded(const std::vector<glm::mat3>&s)const {
	std::vector<glm::mat3x4>ret;
	ret.reserve(s.size());
	for (const auto& v : s)ret.emplace_back(glm::vec4(v[0], 0.0f), glm::vec4(v[1], 0.0f), glm::vec4(v[2], 0.0f));
	return ret;
}
std::vector<uint32_t> GPU::Padded(const std::vector<Triangle>&triangles)const {
	std::vector<uint32_t>ret;
	ret.reserve(triangles.size() * 20);
	for (const auto& triangle : triangles) {
		const auto vertices = triangle.GetVertices();
		for (int i = 0; i < 3; i++) {
			ret.push_back(glm::floatBitsToUint(float(vertices[i].x)));
			ret.push_back(glm::floatBitsToUint(float(vertices[i].y)));
			ret.push_back(glm::floatBitsToUint(float(vertices[i].z)));
			ret.push_back(0);
		}
		for (int i = 0; i < 3; i++) {
			ret.push_back(glm::floatBitsToUint(float(triangle.uv[i].x)));
			ret.push_back(glm::floatBitsToUint(float(triangle.uv[i].y)));
		}
		ret.push_back(triangle.material_id);
		ret.push_back(0);
	}
	return ret;
}
std::vector<uint32_t> GPU::Padded(const std::vector<Material>& materials)const {
	std::vector<uint32_t>ret;
	ret.reserve(materials.size() * 16);
	for (const auto& material : materials) {
		ret.push_back(glm::floatBitsToUint(material.ambient.r));
		ret.push_back(glm::floatBitsToUint(material.ambient.g));
		ret.push_back(glm::floatBitsToUint(material.ambient.b));
		ret.push_back(0);

		ret.push_back(glm::floatBitsToUint(material.diffuse.r));
		ret.push_back(glm::floatBitsToUint(material.diffuse.g));
		ret.push_back(glm::floatBitsToUint(material.diffuse.b));
		ret.push_back(0);

		ret.push_back(glm::floatBitsToUint(material.specular.r));
		ret.push_back(glm::floatBitsToUint(material.specular.g));
		ret.push_back(glm::floatBitsToUint(material.specular.b));
		ret.push_back(glm::floatBitsToUint(material.specular_exp));

		ret.push_back(material.diffuse_texture.x);
		ret.push_back(material.diffuse_texture.y);
		ret.push_back(material.diffuse_texture.z);
		ret.push_back(glm::floatBitsToUint(material.alpha));
	}
	return ret;
}

std::vector<uint32_t>GPU::Padded(const std::vector<Light>& lights)const {
	std::vector<uint32_t>ret;
	ret.reserve(4 + lights.size() * 4);
	ret.push_back((uint32_t)lights.size());
	ret.push_back(0);
	ret.push_back(0);
	ret.push_back(0);
	for (const auto& light : lights) {
		const glm::dvec3& position = light.GetPosition();
		const double power = light.GetPower();
		ret.push_back(glm::floatBitsToUint(float(position.x)));
		ret.push_back(glm::floatBitsToUint(float(position.y)));
		ret.push_back(glm::floatBitsToUint(float(position.z)));
		ret.push_back(glm::floatBitsToUint(float(power)));
	}
	return ret;
}