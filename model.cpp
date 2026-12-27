#include "model.hpp"
#include <plog/Log.h>
#define FAST_OBJ_IMPLEMENTATION
#include "fast_obj/fast_obj.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

namespace model
{

	std::vector<std::shared_ptr<CustomModel>> customModels;

	static std::filesystem::path GetReplacementsFolder(void)
	{
		char executeablePath[MAX_PATH]{};
		GetModuleFileNameA(NULL, executeablePath, MAX_PATH);
		return std::filesystem::path(executeablePath).parent_path() / "replacements";
	}

	void Texture::LoadTexture(std::string name)
	{
		m_TextureName = 0;

		// Always decode to 4 channels: OpenGL would read past the end of a grayscale image uploaded as RGB.
		auto* imageData = stbi_load(name.c_str(), &m_X, &m_Y, &m_Channels, STBI_rgb_alpha);
		if (!imageData)
		{
			PLOG_ERROR << "Could not load " << name << ": " << stbi_failure_reason();
			return;
		}

		const bool hasAlpha = m_Channels == STBI_grey_alpha || m_Channels == STBI_rgb_alpha;
		opengl::originalGlGenTextures(1, &m_TextureName);
		opengl::originalGlBindTexture(GL_TEXTURE_2D, m_TextureName);
		opengl::originalGlTexImage2D(GL_TEXTURE_2D, 0, hasAlpha ? GL_RGBA : GL_RGB, m_X, m_Y, 0, GL_RGBA, GL_UNSIGNED_BYTE, imageData);
		stbi_image_free(imageData);
	}

	CustomModel::CustomModel(std::string name)
	{
		m_Vertices = std::make_shared<std::vector<float>>();
		m_UVs = std::make_shared<std::vector<float>>();
		m_Normals = std::make_shared<std::vector<float>>();

		auto path = GetReplacementsFolder() / name;
		m_FileName = name;
		m_SucessfullyLoadedModel = LoadObj(path.string());
		m_TextureFileName = path.replace_extension(".png").string();
	}

	bool CustomModel::LoadObj(std::string name, bool invertUVs)
	{
		const std::unique_ptr<fastObjMesh, decltype(&fast_obj_destroy)> mesh{ fast_obj_read(name.c_str()), fast_obj_destroy };
		if (!mesh)
		{
			PLOG_ERROR << "Could not read " << name;
			return false;
		}

		// fast_obj doesn't check indices against the file. Index 0 is a blank entry it adds for missing UVs and normals.
		const auto isValid = [&](const fastObjIndex& index)
		{
			return index.p < mesh->position_count && index.t < mesh->texcoord_count && index.n < mesh->normal_count;
		};
		const auto addVertex = [&](const fastObjIndex& index)
		{
			const float* position = &mesh->positions[index.p * 3];
			const float* uv = &mesh->texcoords[index.t * 2];
			const float* normal = &mesh->normals[index.n * 3];
			m_Vertices->insert(m_Vertices->end(), { position[0], position[1], position[2], 0.0f });
			m_UVs->insert(m_UVs->end(), { uv[0], invertUVs ? 1 - uv[1] : uv[1] });
			m_Normals->insert(m_Normals->end(), { normal[0], normal[1], normal[2] });
		};

		const fastObjIndex* corners = mesh->indices;
		for (unsigned int face = 0; face < mesh->face_count; face++)
		{
			// Split quads and larger faces into a fan of triangles.
			for (unsigned int k = 2; k < mesh->face_vertices[face]; k++)
			{
				if (isValid(corners[0]) && isValid(corners[k - 1]) && isValid(corners[k]))
				{
					addVertex(corners[0]);
					addVertex(corners[k - 1]);
					addVertex(corners[k]);
				}
			}
			corners += mesh->face_vertices[face];
		}

		m_IndexCount = m_Vertices->size() / 4;
		return m_IndexCount > 0;
	}

	void Initialise(void)
	{
		std::error_code error;
		std::filesystem::directory_iterator file{ GetReplacementsFolder(), error };
		for (; !error && file != std::filesystem::directory_iterator{}; file.increment(error))
		{
			if (_wcsicmp(file->path().extension().c_str(), L".obj") != 0)
			{
				continue;
			}
			try
			{
				auto customModel = std::make_shared<CustomModel>(file->path().filename().string());
				if (customModel->m_SucessfullyLoadedModel)
				{
					customModels.push_back(customModel);
				}
			}
			catch (const std::exception& exception) // such as a file name that the system code page can't represent
			{
				PLOG_ERROR << "Skipped a model: " << exception.what();
			}
		}
		if (error)
		{
			PLOG_ERROR << "Could not read the replacements folder: " << error.message();
		}
	}
}