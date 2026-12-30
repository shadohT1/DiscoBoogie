#define NOMINMAX
#include "model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <new>
#include <span>
#include <thread>
#include <plog/Log.h>
#define FAST_OBJ_IMPLEMENTATION
#include "fast_obj/fast_obj.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb/stb_image_resize2.h"
#define STB_DXT_IMPLEMENTATION
#include "stb/stb_dxt.h"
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

	void Stored::Put(const void* data, size_t size)
	{
		m_Size = size;
		m_Section.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, size, NULL), CloseHandle);
		void* view = m_Section ? MapViewOfFile(m_Section.get(), FILE_MAP_WRITE, 0, 0, 0) : nullptr;
		if (!view)
		{
			throw std::bad_alloc{};
		}
		memcpy(view, data, size);
		UnmapViewOfFile(view);
	}

	std::shared_ptr<const char> Stored::Look(void) const
	{
		return { static_cast<const char*>(MapViewOfFile(m_Section.get(), FILE_MAP_READ, 0, 0, 0)), UnmapViewOfFile };
	}

	void Texture::Compress(void)
	{
		// Always decode to 4 channels, whatever the file has.
		int channels{ 0 };
		const bool isInside = m_FileData.m_Size > 0;
		const auto file = isInside ? m_FileData.Look() : nullptr;
		if (isInside && !file)
		{
			throw std::bad_alloc{};
		}
		std::unique_ptr<unsigned char, decltype(&free)> pixels{ isInside
			? stbi_load_from_memory(reinterpret_cast<const unsigned char*>(file.get()), m_FileData.m_Size, &m_X, &m_Y, &channels, STBI_rgb_alpha)
			: stbi_load(m_FileName.c_str(), &m_X, &m_Y, &channels, STBI_rgb_alpha), free };
		if (!pixels)
		{
			if (!m_FileName.empty() || isInside)
			{
				PLOG_ERROR << "Could not load a picture " << m_FileName << ": " << stbi_failure_reason();
			}
			// A single pixel will do for a plain colour, or for a surface without bumps.
			m_X = m_Y = 1;
			pixels.reset(static_cast<unsigned char*>(malloc(4)));
			memset(pixels.get(), m_IsBumpMap ? 128 : 255, 4);
		}
		m_FileData = {}; // no longer needed

		for (int channel = 0; channel < 3; channel++)
		{
			if (m_Tint[channel] == 1)
			{
				continue;
			}
			for (int i = channel; i < m_X * m_Y * 4; i += 4)
			{
				pixels.get()[i] = static_cast<unsigned char>(pixels.get()[i] * m_Tint[channel] + 0.5f);
			}
		}

		const bool hasAlpha = !m_IgnoreAlpha && (channels == STBI_grey_alpha || channels == STBI_rgb_alpha);
		m_Format = m_IsBumpMap ? GL_COMPRESSED_RG_RGTC2 : hasAlpha ? GL_COMPRESSED_RGBA_S3TC_DXT5_EXT : GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
		const int blockSize = m_Format == GL_COMPRESSED_RGB_S3TC_DXT1_EXT ? 8 : 16;
		std::vector<unsigned char> levels;
		int x = m_X;
		int y = m_Y;
		while (true)
		{
			// Every 4 by 4 pixels become a block. Those that stick out over the edge repeat the last pixel.
			std::vector<unsigned char> blocks((x + 3) / 4 * ((y + 3) / 4) * blockSize);
			unsigned char* block = blocks.data();
			for (int top = 0; top < y; top += 4)
			{
				for (int left = 0; left < x; left += 4, block += blockSize)
				{
					unsigned char colours[16][4];
					unsigned char directions[16][2];
					for (int i = 0; i < 16; i++)
					{
						const int pixel = std::min(top + i / 4, y - 1) * x + std::min(left + i % 4, x - 1);
						memcpy(colours[i], pixels.get() + pixel * 4, 4);
						memcpy(directions[i], colours[i], 2);
						if (!hasAlpha)
						{
							colours[i][3] = 255;
						}
					}
					if (m_IsBumpMap)
					{
						stb_compress_bc5_block(block, directions[0]);
					}
					else
					{
						stb_compress_dxt_block(block, colours[0], hasAlpha, STB_DXT_HIGHQUAL);
					}
				}
			}
			m_LevelSizes.push_back(blocks.size());
			levels.insert(levels.end(), blocks.begin(), blocks.end());
			if (x == 1 && y == 1)
			{
				m_Levels.Put(levels.data(), levels.size());
				return;
			}

			const int halfX = std::max(x / 2, 1);
			const int halfY = std::max(y / 2, 1);
			pixels.reset(stbir_resize_uint8_linear(pixels.get(), x, y, 0, nullptr, halfX, halfY, 0, hasAlpha ? STBIR_RGBA : STBIR_4CHANNEL));
			if (!pixels)
			{
				throw std::bad_alloc{};
			}
			x = halfX;
			y = halfY;
		}
	}

	CustomModel::CustomModel(std::string name)
	{
		m_Vertices = std::make_shared<std::vector<float>>();
		m_UVs.resize(1);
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
		if (m_SucessfullyLoadedModel)
		{
			StoreCorners();
		}
	}

	void CustomModel::StoreCorners(void)
	{
		m_CornerCount = m_Vertices->size() / 4;
		m_Vertices->insert(m_Vertices->end(), m_Normals->begin(), m_Normals->end());
		for (auto& uvs : m_UVs)
		{
			m_Vertices->insert(m_Vertices->end(), uvs.begin(), uvs.end());
			uvs = std::vector<float>{};
		}
		m_Bends = !m_Shares.empty();
		if (m_Bends)
		{
			m_Shares.resize(m_CornerCount * 8);
			m_Vertices->insert(m_Vertices->end(), m_Shares.begin(), m_Shares.end());
			m_Shares = std::vector<float>{};
		}
		m_Corners.Put(m_Vertices->data(), m_Vertices->size() * sizeof(float));
		m_Vertices.reset();
		m_Normals.reset();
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
			m_UVs[0].insert(m_UVs[0].end(), { uv[0], invertUVs ? 1 - uv[1] : uv[1] });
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
		piece.m_Textures[Colour].m_FileName = std::filesystem::path(name).replace_extension(".png").string();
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

	// The four bones that a vertex is attached to the most, each after how much it follows that one. That adds up to 1.
	static std::array<std::pair<float, cgltf_uint>, 4> GetShares(const cgltf_primitive& primitive, size_t vertex, size_t boneCount)
	{
		std::array<std::pair<float, cgltf_uint>, 8> shares{}; // the most so far, then the next four
		for (int set = 0;; set++)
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
				const bool isBone = weights[i] > 0 && joints[i] < boneCount; // cgltf_validate doesn't check this
				shares[4 + i] = { isBone ? std::min(weights[i], 1.0f) : 0, isBone ? joints[i] : 0 };
			}
			std::sort(shares.begin(), shares.end(), std::greater{});
		}

		std::array<std::pair<float, cgltf_uint>, 4> most{ shares[0], shares[1], shares[2], shares[3] };
		const float total = most[0].first + most[1].first + most[2].first + most[3].first;
		if (total == 0) // not attached to any bone
		{
			most[0].first = 1;
			return most;
		}
		for (auto& share : most)
		{
			share.first /= total;
		}
		return most;
	}

	// Where one vertex goes: the placements of the bones it is attached to, blended by how strongly it follows each.
	static Matrix GetVertexPlacement(const std::vector<Matrix>& placements, const cgltf_primitive& primitive, size_t vertex)
	{
		Matrix blend{};
		for (const auto& [share, bone] : GetShares(primitive, vertex, placements.size()))
		{
			for (int k = 0; k < 16; k++)
			{
				blend[k] += share * placements[bone][k];
			}
		}
		return blend;
	}

	// The name of an object or bone, then those of what it is attached to.
	static std::vector<std::string> GetNames(const cgltf_node* node)
	{
		std::vector<std::string> names;
		for (; node; node = node->parent)
		{
			names.push_back(node->name ? node->name : "");
		}
		return names;
	}

	static std::vector<Bone> ReadBones(const cgltf_skin& skin, const std::vector<Matrix>& placements)
	{
		using namespace DirectX;
		const XMMATRIX toGame = XMMatrixRotationX(XM_PIDIV2); // up is Y in a file, and Z in the game
		std::vector<Bone> bones;
		for (size_t i = 0; i < placements.size(); i++)
		{
			Bone bone{ GetNames(skin.joints[i]) };
			XMStoreFloat4x4(&bone.m_Placement, XMMatrixTranspose(toGame) * XMMATRIX{ placements[i].data() } * toGame);
			bones.push_back(std::move(bone));
		}
		return bones;
	}

	// Finds one of the pictures of a glTF material, if it has that one.
	static void FindPicture(Texture& texture, const cgltf_texture_view& view, const std::string& folder)
	{
		const cgltf_image* image = view.texture ? view.texture->image : nullptr;
		if (image && image->buffer_view)
		{
			const auto* data = cgltf_buffer_view_data(image->buffer_view);
			if (data && image->buffer_view->size > 0)
			{
				texture.m_FileData.Put(data, image->buffer_view->size);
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
			if (size > 0 && cgltf_load_buffer_base64(&options, size, text, &data) == cgltf_result_success)
			{
				const std::unique_ptr<void, decltype(&free)> picture{ data, free };
				texture.m_FileData.Put(data, size);
			}
		}
		else if (image && image->uri)
		{
			// Joined as text, like cgltf does for its other files, so that this can't name a file on another computer.
			std::string name{ image->uri };
			name.resize(cgltf_decode_uri(name.data()));
			texture.m_FileName = folder + "\\" + name;
		}
	}

	static void ReadMaterial(Piece& piece, const cgltf_material& material, const std::string& folder)
	{
		auto& colour = piece.m_Textures[Colour];
		auto& shine = piece.m_Textures[Shine];
		auto& glow = piece.m_Textures[Glow];
		const auto& surface = material.pbr_metallic_roughness;
		piece.m_Material = material.name ? material.name : "";
		for (int channel = 0; channel < 3; channel++)
		{
			// Unlike the values in a picture, these are linear.
			colour.m_Tint[channel] = std::pow(std::clamp(surface.base_color_factor[channel], 0.0f, 1.0f), 1 / 2.2f);
			glow.m_Tint[channel] = std::pow(std::clamp(material.emissive_factor[channel], 0.0f, 1.0f), 1 / 2.2f);
		}
		shine.m_Tint[1] = std::clamp(surface.roughness_factor, 0.0f, 1.0f);
		shine.m_Tint[2] = std::clamp(surface.metallic_factor, 0.0f, 1.0f);
		colour.m_IgnoreAlpha = material.alpha_mode == cgltf_alpha_mode_opaque;
		piece.m_Cutoff = material.alpha_mode == cgltf_alpha_mode_mask ? material.alpha_cutoff : 0.0f;
		FindPicture(colour, surface.base_color_texture, folder);
		FindPicture(piece.m_Textures[Bumps], material.normal_texture, folder);
		FindPicture(shine, surface.metallic_roughness_texture, folder);
		FindPicture(glow, material.emissive_texture, folder);
	}

	static std::vector<Joint> ReadJoints(const cgltf_data& data)
	{
		using namespace DirectX;
		std::vector<Joint> joints;
		for (const auto& node : std::span{ data.nodes, data.nodes_count })
		{
			XMVECTOR form[FormCount]{
				XMVectorSet(node.translation[0], node.translation[1], node.translation[2], 0),
				XMVectorSet(node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]),
				XMVectorSet(node.scale[0], node.scale[1], node.scale[2], 0),
			};
			if (node.has_matrix)
			{
				XMMatrixDecompose(&form[Size], &form[Turn], &form[Shift], XMMATRIX{ node.matrix });
			}
			Joint joint{ node.parent ? static_cast<int>(node.parent - data.nodes) : -1 };
			for (int i = 0; i < FormCount; i++)
			{
				XMStoreFloat4(&joint.m_Form[i], form[i]);
			}
			joints.push_back(joint);
		}
		return joints;
	}

	static std::vector<Animation> ReadAnimations(const cgltf_data& data)
	{
		std::vector<Animation> animations;
		for (const auto& source : std::span{ data.animations, data.animations_count })
		{
			Animation animation{ source.name ? source.name : "" };
			float start{ 0 }; // Blender's first picture has number 1, which leaves a gap before it
			float end{ 0 };
			for (const auto& channel : std::span{ source.channels, source.channels_count })
			{
				const auto& sampler = *channel.sampler;
				const int form = channel.target_path - cgltf_animation_path_type_translation;
				if (!channel.target_node || form < Shift || form > Size || sampler.input->count == 0)
				{
					continue;
				}
				Track track{ static_cast<int>(channel.target_node - data.nodes), form, sampler.interpolation == cgltf_interpolation_type_step };
				// ponytail: straight lines between the values of a "cubic spline", which come with a slope before and after each
				const bool isCurved = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
				for (size_t i = 0; i < sampler.input->count; i++)
				{
					float moment{ 0 };
					DirectX::XMFLOAT4 value{};
					cgltf_accessor_read_float(sampler.input, i, &moment, 1);
					cgltf_accessor_read_float(sampler.output, isCurved ? i * 3 + 1 : i, &value.x, 4);
					track.m_Moments.push_back(moment);
					track.m_Values.push_back(value);
				}
				start = animation.m_Tracks.empty() ? track.m_Moments.front() : std::min(start, track.m_Moments.front());
				end = std::max(end, track.m_Moments.back());
				animation.m_Tracks.push_back(std::move(track));
			}
			for (auto& track : animation.m_Tracks)
			{
				for (float& moment : track.m_Moments)
				{
					moment = (moment - start) / (end > start ? end - start : 1);
				}
			}
			animations.push_back(std::move(animation));
		}
		return animations;
	}

	// Loads the shape, colours, bones and animations of a .glb or .gltf file. The shape is as it stands while nothing moves,
	// except for what is attached to bones: that stays straight, and the graphics card bends it.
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

		// The game can switch a part from one UV map to another, so keep as many as any object has.
		for (const auto& mesh : std::span{ data->meshes, data->meshes_count })
		{
			for (const auto& primitive : std::span{ mesh.primitives, mesh.primitives_count })
			{
				while (cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, m_UVs.size()))
				{
					m_UVs.emplace_back();
				}
			}
		}

		const auto addTriangles = [&](const cgltf_primitive& primitive, const std::vector<Matrix>& placements, size_t boneCount)
		{
			const cgltf_accessor* positions = cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
			const cgltf_accessor* normals = cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
			const int colourMap = primitive.material ? primitive.material->pbr_metallic_roughness.base_color_texture.texcoord : 0;
			std::vector<const cgltf_accessor*> uvs{ cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, colourMap) };
			while (uvs.size() < m_UVs.size())
			{
				const cgltf_accessor* map = cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, uvs.size());
				uvs.push_back(map ? map : uvs[0]);
			}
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
				float normal[3]{};
				cgltf_accessor_read_float(positions, index, position, 3);
				if (normals)
				{
					cgltf_accessor_read_float(normals, index, normal, 3);
				}
				placement = GetVertexPlacement(placements, primitive, index);
				const auto placed = place(position, 1);
				const auto direction = place(normal, 0);
				if (boneCount > 0)
				{
					const auto shares = GetShares(primitive, index, boneCount);
					m_Shares.resize(m_Vertices->size() / 4 * 8); // whatever is stiff has none
					for (const auto& share : shares)
					{
						m_Shares.push_back(share.second);
					}
					for (const auto& share : shares)
					{
						m_Shares.push_back(share.first);
					}
				}
				m_Vertices->insert(m_Vertices->end(), { placed[0], placed[1], placed[2], 0.0f });
				m_Normals->insert(m_Normals->end(), direction.begin(), direction.end());
				for (size_t map = 0; map < uvs.size(); map++)
				{
					float uv[2]{};
					if (uvs[map])
					{
						cgltf_accessor_read_float(uvs[map], index, uv, 2);
					}
					m_UVs[map].insert(m_UVs[map].end(), { uv[0], uv[1] });
				}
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
				object.m_Joint = node.skin ? -1 : static_cast<int>(&node - data->nodes);
				for (const auto& primitive : std::span{ node.mesh->primitives, node.mesh->primitives_count })
				{
					if (primitive.material != material)
					{
						continue;
					}
					const auto placements = GetPlacements(node);
					const size_t boneCount = node.skin ? node.skin->joints_count : 0;
					if (boneCount > 0 && boneCount <= mostBones)
					{
						object.m_Bones = ReadBones(*node.skin, placements);
						addTriangles(primitive, { Matrix{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }, boneCount);
						continue;
					}
					if (boneCount > 0)
					{
						PLOG_WARNING << "Part of " << name << " won't bend: it has " << boneCount << " bones, and " << mostBones << " is the most";
					}
					addTriangles(primitive, placements, 0);
				}
				object.m_Count = m_Vertices->size() / 4 - object.m_First;
				if (object.m_Count > 0)
				{
					object.m_Names = GetNames(&node);
					m_ObjectPieces.push_back(std::move(object));
				}
			}
			piece.m_Count = m_Vertices->size() / 4 - piece.m_First;
			if (piece.m_Count > 0)
			{
				if (material)
				{
					ReadMaterial(piece, *material, folder);
				}
				m_Pieces.push_back(std::move(piece));
			}
		}
		m_HasBounds = std::any_of(data->nodes, data->nodes + data->nodes_count, [](const cgltf_node& node)
		{
			// Blender adds .001 and so on to a name that it already has.
			return node.name && _strnicmp(node.name, "bounds", 6) == 0 && (node.name[6] == '\0' || node.name[6] == '.');
		});
		for (const auto& node : std::span{ data->nodes, data->nodes_count })
		{
			if (node.name && _strnicmp(node.name, "keep ", 5) == 0)
			{
				m_Kept.push_back(node.name + 5);
			}
		}
		m_Joints = ReadJoints(*data);
		m_Animations = ReadAnimations(*data);
		return !m_Pieces.empty();
	}

	bool IsSkinOf(const std::string& picture, const std::string& material)
	{
		const size_t dot = picture.find('.');
		return dot != std::string::npos && _stricmp(material.c_str(), ("base" + picture.substr(dot)).c_str()) == 0;
	}

	static void FindSkins(const std::vector<std::string>& pictures)
	{
		for (const auto& customModel : customModels)
		{
			for (auto& piece : customModel->m_Pieces)
			{
				for (const auto& picture : pictures)
				{
					const auto name = std::filesystem::path(picture).stem().string();
					if (IsSkinOf(name, piece.m_Material))
					{
						Texture skin = piece.m_Textures[Colour]; // for its tint
						skin.m_FileName = picture;
						skin.m_FileData = {};
						skin.m_Skin = name;
						piece.m_Textures.push_back(std::move(skin));
					}
				}
			}
		}
	}

	// Compresses the pictures of all models while the game goes on, as that takes a second or two.
	static void CompressTextures(void)
	{
		static std::vector<std::pair<CustomModel*, Texture*>> work;
		static std::atomic<size_t> next{ 0 };
		for (const auto& customModel : customModels)
		{
			for (auto& piece : customModel->m_Pieces)
			{
				for (auto& texture : piece.m_Textures)
				{
					work.push_back({ customModel.get(), &texture });
					customModel->m_TexturesLeft++;
				}
			}
		}

		const auto doWork = [](void*) -> DWORD
		{
			for (size_t i = next++; i < work.size(); i = next++)
			{
				try
				{
					work[i].second->Compress();
					work[i].first->m_TexturesLeft--;
				}
				catch (const std::bad_alloc&)
				{
					PLOG_ERROR << "Not enough memory for the pictures of " << work[i].first->m_FileName;
				}
			}
			return 0;
		};
		for (unsigned int i = 0; i < std::clamp(std::thread::hardware_concurrency(), 1u, 4u); i++)
		{
			HANDLE thread = CreateThread(NULL, 0, doWork, NULL, 0, NULL);
			if (thread)
			{
				SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
				CloseHandle(thread);
			}
		}
	}

	void Initialise(void)
	{
		std::vector<std::string> pictures;
		std::error_code error;
		std::filesystem::directory_iterator file{ GetReplacementsFolder(), error };
		for (; !error && file != std::filesystem::directory_iterator{}; file.increment(error))
		{
			const bool isPicture = HasExtension(file->path(), L".png") || HasExtension(file->path(), L".jpg");
			if (!isPicture && !HasExtension(file->path(), L".obj") && !HasExtension(file->path(), L".glb") &&
				!HasExtension(file->path(), L".gltf"))
			{
				continue;
			}
			try
			{
				if (isPicture)
				{
					pictures.push_back(file->path().string());
					continue;
				}
				auto customModel = std::make_shared<CustomModel>(file->path().filename().string());
				if (customModel->m_SucessfullyLoadedModel)
				{
					customModels.push_back(customModel);
				}
			}
			catch (const std::exception& exception) // such as a file name that the system code page can't represent
			{
				PLOG_ERROR << "Skipped a file: " << exception.what();
			}
		}
		if (error)
		{
			PLOG_ERROR << "Could not read the replacements folder: " << error.message();
		}
		FindSkins(pictures);
		CompressTextures();
	}
}