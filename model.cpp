#include "model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <plog/Log.h>
#define FAST_OBJ_IMPLEMENTATION
#include "fast_obj/fast_obj.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define CGLTF_IMPLEMENTATION
#include "cgltf/cgltf.h"

namespace model
{

	std::vector<std::shared_ptr<CustomModel>> customModels;

	static std::filesystem::path GetReplacementsFolder(void)
	{
		char executeablePath[MAX_PATH]{};
		GetModuleFileNameA(NULL, executeablePath, MAX_PATH);
		return std::filesystem::path(executeablePath).parent_path() / "replacements";
	}

	static bool HasExtension(const std::filesystem::path& path, const wchar_t* extension)
	{
		return _wcsicmp(path.extension().c_str(), extension) == 0;
	}

	void Texture::LoadTexture(void)
	{
		m_TextureName = 0;

		// Always decode to 4 channels: OpenGL would read past the end of a grayscale image uploaded as RGB.
		auto* imageData = m_FileData.empty()
			? stbi_load(m_FileName.c_str(), &m_X, &m_Y, &m_Channels, STBI_rgb_alpha)
			: stbi_load_from_memory(m_FileData.data(), m_FileData.size(), &m_X, &m_Y, &m_Channels, STBI_rgb_alpha);
		if (!imageData)
		{
			PLOG_ERROR << "Could not load a picture " << m_FileName << ": " << stbi_failure_reason();
			return;
		}

		for (int channel = 0; channel < 3; channel++)
		{
			if (m_Tint[channel] == 1)
			{
				continue;
			}
			for (int i = channel; i < m_X * m_Y * 4; i += 4)
			{
				imageData[i] = static_cast<stbi_uc>(imageData[i] * m_Tint[channel] + 0.5f);
			}
		}

		const bool hasAlpha = !m_IgnoreAlpha && (m_Channels == STBI_grey_alpha || m_Channels == STBI_rgb_alpha);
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

		const auto path = GetReplacementsFolder() / name;
		m_FileName = name;
		if (HasExtension(path, L".obj"))
		{
			m_SucessfullyLoadedModel = LoadObj(path.string());
		}
		else
		{
			// Unlike OBJ, glTF settles the size and which way is up, and the game uses the same units.
			m_Scale = { 1, 1, 1 };
			m_Rotate = { 0, 1, 0, 0 };
			m_Translate = { 0, 0, 0 };
			m_SucessfullyLoadedModel = LoadGltf(path.string());
		}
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

		Piece piece;
		piece.m_Count = m_Vertices->size() / 4;
		piece.m_Texture.m_FileName = std::filesystem::path(name).replace_extension(".png").string();
		m_Pieces.push_back(piece);
		return piece.m_Count > 0;
	}

	// cgltf_validate reads some data before it checks where that is, and its 32-bit sums can overflow. So first refuse
	// blocks of data outside the file and numbers that are far too large.
	static bool IsSafeToValidate(const cgltf_data& data)
	{
		constexpr cgltf_size mostBytes = 1 << 30;
		constexpr cgltf_size mostElements = 1 << 23;
		const auto isViewSafe = [](const cgltf_buffer_view& view)
		{
			return uint64_t{ view.offset } + view.size <= view.buffer->size;
		};
		const auto isAccessorSafe = [](const cgltf_accessor& accessor)
		{
			return accessor.count <= mostElements && accessor.stride < 256 && accessor.offset <= mostBytes &&
				accessor.sparse.count <= accessor.count &&
				accessor.sparse.indices_byte_offset <= mostBytes && accessor.sparse.values_byte_offset <= mostBytes;
		};
		return std::all_of(data.buffer_views, data.buffer_views + data.buffer_views_count, isViewSafe) &&
			std::all_of(data.accessors, data.accessors + data.accessors_count, isAccessorSafe);
	}

	using Matrix = std::array<float, 16>; // its columns one after the other

	// Where a mesh stands in its model: one matrix or, if it is attached to bones, one for each bone.
	static std::vector<Matrix> GetPlacements(const cgltf_node& node)
	{
		const cgltf_skin* skin = node.skin;
		if (!skin || skin->joints_count == 0)
		{
			std::vector<Matrix> placements(1);
			cgltf_node_transform_world(&node, placements[0].data());
			return placements;
		}

		std::vector<Matrix> placements(skin->joints_count);
		for (size_t joint = 0; joint < placements.size(); joint++)
		{
			Matrix bone;
			Matrix meshToBone{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
			cgltf_node_transform_world(skin->joints[joint], bone.data());
			if (skin->inverse_bind_matrices && joint < skin->inverse_bind_matrices->count)
			{
				cgltf_accessor_read_float(skin->inverse_bind_matrices, joint, meshToBone.data(), 16);
			}
			for (int i = 0; i < 16; i++)
			{
				const float* column = &meshToBone[i / 4 * 4];
				const float* row = &bone[i % 4];
				placements[joint][i] = row[0] * column[0] + row[4] * column[1] + row[8] * column[2] + row[12] * column[3];
			}
		}
		return placements;
	}

	// Where one vertex goes: the placements of the bones it is attached to, blended by how strongly it follows each.
	static Matrix GetVertexPlacement(const std::vector<Matrix>& placements, const cgltf_primitive& primitive, size_t vertex)
	{
		Matrix blend{};
		float total{ 0 };
		for (int set = 0;; set++) // each set names four more bones
		{
			const cgltf_accessor* jointSet = cgltf_find_accessor(&primitive, cgltf_attribute_type_joints, set);
			const cgltf_accessor* weightSet = cgltf_find_accessor(&primitive, cgltf_attribute_type_weights, set);
			cgltf_uint joints[4]{};
			float weights[4]{};
			if (!jointSet || !weightSet ||
				!cgltf_accessor_read_uint(jointSet, vertex, joints, 4) || !cgltf_accessor_read_float(weightSet, vertex, weights, 4))
			{
				break;
			}
			for (int i = 0; i < 4; i++)
			{
				if (joints[i] >= placements.size()) // cgltf_validate doesn't check this
				{
					continue;
				}
				total += weights[i];
				for (int k = 0; k < 16; k++)
				{
					blend[k] += weights[i] * placements[joints[i]][k];
				}
			}
		}

		if (!(total > 0)) // not attached to any bone
		{
			return placements[0];
		}
		for (float& value : blend)
		{
			value /= total;
		}
		return blend;
	}

	// A glTF material's colour, or its colour picture if it has one. (The other pictures are for lighting.)
	static Texture GetTexture(const cgltf_material* material, const std::string& folder)
	{
		// Plain colours tint a single white pixel, in the simplest format that stb_image can read.
		static constexpr char whitePixel[]{ "P6 1 1 255 \xFF\xFF\xFF" };
		Texture texture;
		texture.m_FileData.assign(std::begin(whitePixel), std::end(whitePixel));
		if (!material)
		{
			return texture;
		}

		const auto& colour = material->pbr_metallic_roughness;
		for (int channel = 0; channel < 3; channel++)
		{
			// Unlike the values in a picture, this one is linear.
			texture.m_Tint[channel] = std::pow(std::clamp(colour.base_color_factor[channel], 0.0f, 1.0f), 1 / 2.2f);
		}
		texture.m_IgnoreAlpha = material->alpha_mode == cgltf_alpha_mode_opaque;

		const cgltf_image* image = colour.base_color_texture.texture ? colour.base_color_texture.texture->image : nullptr;
		if (image && image->buffer_view)
		{
			if (const auto* data = cgltf_buffer_view_data(image->buffer_view))
			{
				texture.m_FileData.assign(data, data + image->buffer_view->size);
			}
		}
		else if (image && image->uri && strncmp(image->uri, "data:", 5) == 0)
		{
			// The picture itself as text, such as data:image/png;base64,iVBORw0KGgo=
			const cgltf_options options{};
			const char* comma = strchr(image->uri, ',');
			const char* text = comma ? comma + 1 : "";
			const size_t size = strcspn(text, "=") * 3 / 4;
			void* data{ nullptr };
			if (cgltf_load_buffer_base64(&options, size, text, &data) == cgltf_result_success)
			{
				texture.m_FileData.assign(static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + size);
				free(data);
			}
		}
		else if (image && image->uri)
		{
			// Joined as text, like cgltf does for its other files, so that this can't name a file on another computer.
			std::string name{ image->uri };
			name.resize(cgltf_decode_uri(name.data()));
			texture.m_FileName = folder + "\\" + name;
			texture.m_FileData.clear();
		}
		return texture;
	}

	// Loads the shape and colours of a .glb or .gltf file, as it stands without animation.
	bool CustomModel::LoadGltf(std::string name)
	{
		const cgltf_options options{};
		cgltf_data* parsed{ nullptr };
		cgltf_result result = cgltf_parse_file(&options, name.c_str(), &parsed);
		const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data{ parsed, cgltf_free };
		if (result == cgltf_result_success)
		{
			result = cgltf_load_buffers(&options, parsed, name.c_str());
		}
		if (result == cgltf_result_success)
		{
			result = IsSafeToValidate(*data) ? cgltf_validate(parsed) : cgltf_result_invalid_gltf;
		}
		if (result != cgltf_result_success)
		{
			PLOG_ERROR << "Could not read " << name << ": cgltf error " << result;
			return false;
		}

		const auto addTriangles = [&](const cgltf_primitive& primitive, const std::vector<Matrix>& placements)
		{
			const int uvSet = primitive.material ? primitive.material->pbr_metallic_roughness.base_color_texture.texcoord : 0;
			const cgltf_accessor* positions = cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
			const cgltf_accessor* normals = cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
			const cgltf_accessor* uvs = cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, uvSet);
			float position[3]{};
			if (primitive.type != cgltf_primitive_type_triangles || primitive.has_draco_mesh_compression ||
				!positions || !cgltf_accessor_read_float(positions, 0, position, 3))
			{
				PLOG_WARNING << "Left out part of " << name << ": not a plain, uncompressed list of triangles";
				return;
			}

			// Moves a point (w = 1) or direction (w = 0) into place, and from glTF's axes (Y is up) to the game's (Z is up).
			Matrix placement;
			const auto place = [&](const float (&v)[3], float w)
			{
				const auto row = [&](int i) { return placement[i] * v[0] + placement[i + 4] * v[1] + placement[i + 8] * v[2] + placement[i + 12] * w; };
				return std::array<float, 3>{ row(0), -row(2), row(1) };
			};
			const size_t cornerCount = primitive.indices ? primitive.indices->count : positions->count;
			for (size_t i = 0; i < cornerCount / 3 * 3; i++)
			{
				size_t index = primitive.indices ? cgltf_accessor_read_index(primitive.indices, i) : i;
				if (index >= positions->count) // cgltf_validate misses indices that a "sparse" block replaces
				{
					index = 0;
				}
				float normal[3]{}, uv[2]{};
				cgltf_accessor_read_float(positions, index, position, 3);
				if (normals)
				{
					cgltf_accessor_read_float(normals, index, normal, 3);
				}
				if (uvs)
				{
					cgltf_accessor_read_float(uvs, index, uv, 2);
				}
				placement = GetVertexPlacement(placements, primitive, index);
				const auto placed = place(position, 1);
				const auto direction = place(normal, 0);
				m_Vertices->insert(m_Vertices->end(), { placed[0], placed[1], placed[2], 0.0f });
				m_Normals->insert(m_Normals->end(), direction.begin(), direction.end());
				m_UVs->insert(m_UVs->end(), { uv[0], uv[1] });
			}
		};

		// One piece for each material, and a last one for whatever has none.
		const auto folder = std::filesystem::path(name).parent_path().string();
		for (cgltf_size i = 0; i <= data->materials_count; i++)
		{
			const cgltf_material* material = i < data->materials_count ? &data->materials[i] : nullptr;
			Piece piece;
			piece.m_First = m_Vertices->size() / 4;
			for (const auto& node : std::span{ data->nodes, data->nodes_count })
			{
				if (!node.mesh)
				{
					continue;
				}
				ObjectPiece object;
				object.m_First = m_Vertices->size() / 4;
				object.m_Piece = m_Pieces.size();
				for (const auto& primitive : std::span{ node.mesh->primitives, node.mesh->primitives_count })
				{
					if (primitive.material == material)
					{
						addTriangles(primitive, GetPlacements(node));
					}
				}
				object.m_Count = m_Vertices->size() / 4 - object.m_First;
				if (object.m_Count > 0)
				{
					for (const cgltf_node* named = &node; named; named = named->parent)
					{
						object.m_Names.push_back(named->name ? named->name : "");
					}
					m_ObjectPieces.push_back(std::move(object));
				}
			}
			piece.m_Count = m_Vertices->size() / 4 - piece.m_First;
			if (piece.m_Count > 0)
			{
				piece.m_Texture = GetTexture(material, folder);
				m_Pieces.push_back(std::move(piece));
			}
		}
		m_HasBounds = std::any_of(data->nodes, data->nodes + data->nodes_count, [](const cgltf_node& node)
		{
			// Blender adds .001 and so on to a name that it already has.
			return node.name && _strnicmp(node.name, "bounds", 6) == 0 && (node.name[6] == '\0' || node.name[6] == '.');
		});
		return !m_Pieces.empty();
	}

	void Initialise(void)
	{
		std::error_code error;
		std::filesystem::directory_iterator file{ GetReplacementsFolder(), error };
		for (; !error && file != std::filesystem::directory_iterator{}; file.increment(error))
		{
			if (!HasExtension(file->path(), L".obj") && !HasExtension(file->path(), L".glb") && !HasExtension(file->path(), L".gltf"))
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