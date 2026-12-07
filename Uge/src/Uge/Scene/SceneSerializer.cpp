#include <ugpch.h>
#include "SceneSerializer.h"

#include "Uge/Core/Utf8.h"
#include "Uge/Scene/Entity.h"
#include "Uge/Scene/Components.h"
#include "Uge/Scripting/ScriptEngine.h"

#include "Uge/Project/Project.h"

#include <fstream>

#include <yaml-cpp/yaml.h>


namespace YAML {

	template<>
	struct convert<glm::vec2>
	{
		static Node encode(const glm::vec2& rhs)
		{
			Node node;
			node.push_back(rhs.x);
			node.push_back(rhs.y);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}

		static bool decode(const Node& node, glm::vec2& rhs)
		{
			if (!node.IsSequence() || node.size() != 2)
				return false;

			rhs.x = node[0].as<float>();
			rhs.y = node[1].as<float>();
			return true;
		}
	};

	template<>
	struct convert<glm::vec3>
	{
		static Node encode(const glm::vec3& rhs)
		{
			Node node;
			node.push_back(rhs.x);
			node.push_back(rhs.y);
			node.push_back(rhs.z);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}

		static bool decode(const Node& node, glm::vec3& rhs)
		{
			if (!node.IsSequence() || node.size() != 3)
				return false;

			rhs.x = node[0].as<float>();
			rhs.y = node[1].as<float>();
			rhs.z = node[2].as<float>();
			return true;
		}
	};

	template<>
	struct convert<glm::vec4>
	{
		static Node encode(const glm::vec4& rhs)
		{
			Node node;
			node.push_back(rhs.x);
			node.push_back(rhs.y);
			node.push_back(rhs.z);
			node.push_back(rhs.w);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}

		static bool decode(const Node& node, glm::vec4& rhs)
		{
			if (!node.IsSequence() || node.size() != 4)
				return false;

			rhs.x = node[0].as<float>();
			rhs.y = node[1].as<float>();
			rhs.z = node[2].as<float>();
			rhs.w = node[3].as<float>();
			return true;
		}
	};

	template<>
	struct convert<Uge::UUID>
	{
		static Node encode(const Uge::UUID& uuid)
		{
			Node node;
			node.push_back((uint64_t)uuid);
			return node;
		}

		static bool decode(const Node& node, Uge::UUID& uuid)
		{
			uuid = node.as<uint64_t>();
			return true;
		}
	};

}

namespace Uge
{

#define WRITE_SCRIPT_FIELD(FieldType, Type)           \
			case ScriptFieldType::FieldType:          \
				out << scriptField.GetValue<Type>();  \
				break

#define READ_SCRIPT_FIELD(FieldType, Type)             \
	case ScriptFieldType::FieldType:                   \
	{                                                  \
		Type data = scriptField["Data"].as<Type>();    \
		fieldInstance.SetValue(data);                  \
		break;                                         \
	}

	// Whether a script field's value can be saved: every type except None.
	static bool IsSerializableFieldType(ScriptFieldType type)
	{
		return type != ScriptFieldType::None;
	}

	YAML::Emitter& operator<<(YAML::Emitter& out, const glm::vec2& v)
	{
		out << YAML::Flow;
		out << YAML::BeginSeq << v.x << v.y << YAML::EndSeq;
		return out;
	}

	YAML::Emitter& operator<<(YAML::Emitter& out, const glm::vec3& v)
	{
		out << YAML::Flow;
		out << YAML::BeginSeq << v.x << v.y << v.z << YAML::EndSeq;
		return out;
	}

	YAML::Emitter& operator<<(YAML::Emitter& out, const glm::vec4& v)
	{
		out << YAML::Flow;
		out << YAML::BeginSeq << v.x << v.y << v.z << v.w << YAML::EndSeq;
		return out;
	}

	// Reads an optional bool into `out`, which is unchanged when the key is absent. Takes
	// any spelling yaml-cpp knows, and 1 or 0. Anything else keeps `out` and warns, rather
	// than failing the whole scene.
	static void ReadBool(const YAML::Node& node, const char* key, bool& out)
	{
		const YAML::Node value = node[key];
		if (!value)
		{
			return;
		}

		if (YAML::convert<bool>::decode(value, out))
		{
			return;
		}

		int number = 0;
		if (YAML::convert<int>::decode(value, number))
		{
			out = number != 0;
			return;
		}

		UG_CORE_WARN("SceneSerializer: '{0}' is not a boolean ({1}); keeping {2}",
			key, value.IsScalar() ? value.Scalar() : std::string("<not a scalar>"), out);
	}

	static void SerializeEntity(YAML::Emitter& out, Entity entity)
	{
		UG_CORE_ASSERT(entity.HasComponent<IDComponent>());

		out << YAML::BeginMap;	// Entity
		out << YAML::Key << "Entity" << YAML::Value << entity.GetUUID();

#pragma region TagComponent
		if (entity.HasComponent<TagComponent>())
		{
			out << YAML::Key << "TagComponent";
			out << YAML::BeginMap; // TagComponent

			auto& tag = entity.GetComponent<TagComponent>().Tag;
			out << YAML::Key << "Tag" << YAML::Value << tag;

			out << YAML::EndMap; // TagComponent
		}
#pragma endregion

#pragma region TransformComponent
		if (entity.HasComponent<TransformComponent>())
		{
			out << YAML::Key << "TransformComponent";
			out << YAML::BeginMap; // TransformComponent

			auto& tc = entity.GetComponent<TransformComponent>();
			out << YAML::Key << "Translation" << YAML::Value << tc.Translation;
			out << YAML::Key << "Rotation" << YAML::Value << tc.Rotation;
			out << YAML::Key << "Scale" << YAML::Value << tc.Scale;

			out << YAML::EndMap; // TransformComponent
		}
#pragma endregion

#pragma region CameraComponent
		if (entity.HasComponent<CameraComponent>())
		{
			out << YAML::Key << "CameraComponent";
			out << YAML::BeginMap; // CameraComponent

			auto& cameraComponent = entity.GetComponent<CameraComponent>();
			auto& camera = cameraComponent.Cam;

			out << YAML::Key << "Camera" << YAML::Value;
			out << YAML::BeginMap; // Camera
			out << YAML::Key << "ProjectionType" << YAML::Value << (int)camera.GetProjectionType();
			out << YAML::Key << "PerspectiveFOV" << YAML::Value << camera.GetPerspVerticalFOV();
			out << YAML::Key << "PerspectiveNear" << YAML::Value << camera.GetPerspNearClip();
			out << YAML::Key << "PerspectiveFar" << YAML::Value << camera.GetPerspFarClip();
			out << YAML::Key << "OrthographicSize" << YAML::Value << camera.GetOrthoSize();
			out << YAML::Key << "OrthographicNear" << YAML::Value << camera.GetOrthoNearClip();
			out << YAML::Key << "OrthographicFar" << YAML::Value << camera.GetOrthoFarClip();
			out << YAML::EndMap; // Camera

			out << YAML::Key << "Primary" << YAML::Value << cameraComponent.Primary;
			out << YAML::Key << "FixedAspectRatio" << YAML::Value << cameraComponent.FixedAspectRatio;

			out << YAML::EndMap; // CameraComponent
		}
#pragma endregion

#pragma region ScriptComponent
		if (entity.HasComponent<ScriptComponent>())
		{
			out << YAML::Key << "ScriptComponent";

			out << YAML::BeginMap; // ScriptComponent

			auto& scriptComponent = entity.GetComponent<ScriptComponent>();

			out << YAML::Key << "ClassName" << YAML::Value << scriptComponent.ClassName;

			// Written from the stored values rather than the class, so they are kept even when
			// the class isn't loaded.
			Ref<ScriptClass> entityClass = ScriptEngine::GetEntityClass(scriptComponent.ClassName);
			ScriptFieldMap* entityFields = ScriptEngine::GetScriptFieldMap(entity.GetUUID());

			if (entityFields && !entityFields->empty())
			{
				out << YAML::Key << "ScriptFields" << YAML::Value;
				out << YAML::BeginSeq;
				for (const auto& [name, scriptField] : *entityFields)
				{
					// With the class loaded, a value for a field it no longer has is dropped.
					// Without the class, every value is kept.
					if (entityClass && entityClass->GetFields().find(name) == entityClass->GetFields().end())
					{
						continue;
					}

					const ScriptFieldType type = scriptField.Field.Type;

					// The switch below has no case for None.
					if (!IsSerializableFieldType(type))
					{
						continue;
					}

					out << YAML::BeginMap; // ScriptField
					out << YAML::Key << "Name" << YAML::Value << name;
					out << YAML::Key << "Type" << YAML::Value << Utils::ScriptFieldTypeToString(type);

					out << YAML::Key << "Data" << YAML::Value;
					switch (type)
					{
						WRITE_SCRIPT_FIELD(Float,	float);
						WRITE_SCRIPT_FIELD(Double,	double);
						WRITE_SCRIPT_FIELD(Bool,	bool);
						WRITE_SCRIPT_FIELD(Short,	int16_t);
						WRITE_SCRIPT_FIELD(Int,		int32_t);
						WRITE_SCRIPT_FIELD(Long,	int64_t);
						WRITE_SCRIPT_FIELD(UShort,	uint16_t);
						WRITE_SCRIPT_FIELD(UInt,	uint32_t);
						WRITE_SCRIPT_FIELD(ULong,	uint64_t);
						WRITE_SCRIPT_FIELD(Vector2, glm::vec2);
						WRITE_SCRIPT_FIELD(Vector3, glm::vec3);
						WRITE_SCRIPT_FIELD(Vector4, glm::vec4);
						WRITE_SCRIPT_FIELD(Entity,	UUID);
						// yaml-cpp writes an 8-bit integer as a character, and reads it back as a number.
						case ScriptFieldType::Byte:
							out << (int)scriptField.GetValue<int8_t>();
							break;
						case ScriptFieldType::UByte:
							out << (int)scriptField.GetValue<uint8_t>();
							break;
						case ScriptFieldType::Char:
						{
							// The character the UTF-16 code unit stands for, and 0 as an empty string.
							const uint16_t character = scriptField.GetValue<uint16_t>();
							out << (character != 0 ? Utf8::Encode(character) : std::string());
							break;
						}
						case ScriptFieldType::String:
							out << scriptField.GetString();
							break;
					}
					out << YAML::EndMap; // ScriptField
				}
				out << YAML::EndSeq;
			}

			
			

			out << YAML::EndMap; // ScriptComponent
		}
#pragma endregion

#pragma region SpriteRendererComponent
		if (entity.HasComponent<SpriteRendererComponent>())
		{
			out << YAML::Key << "SpriteRendererComponent";
			out << YAML::BeginMap; // SpriteRendererComponent

			auto& spriteRendererComponent = entity.GetComponent<SpriteRendererComponent>();
			out << YAML::Key << "Color" << YAML::Value << spriteRendererComponent.Color;

			out << YAML::Key << "TextureHandle" << YAML::Value << spriteRendererComponent.Texture;

			
			out << YAML::Key << "TilingFactor" << YAML::Value << spriteRendererComponent.TilingFactor;


			out << YAML::EndMap; // SpriteRendererComponent
		}
#pragma endregion

#pragma region MeshComponent
		if (entity.HasComponent<MeshComponent>())
		{
			out << YAML::Key << "MeshComponent";
			out << YAML::BeginMap; // MeshComponent

			auto& meshComponent = entity.GetComponent<MeshComponent>();
			out << YAML::Key << "MeshHandle" << YAML::Value << meshComponent.Mesh;

			out << YAML::EndMap; // MeshComponent
		}
#pragma endregion

#pragma region SkyLightComponent
		if (entity.HasComponent<SkyLightComponent>())
		{
			out << YAML::Key << "SkyLightComponent";
			out << YAML::BeginMap; // SkyLightComponent

			auto& skyLightComponent = entity.GetComponent<SkyLightComponent>();
			out << YAML::Key << "EnvironmentHandle" << YAML::Value << skyLightComponent.Environment;
			out << YAML::Key << "Intensity" << YAML::Value << skyLightComponent.Intensity;

			out << YAML::EndMap; // SkyLightComponent
		}
#pragma endregion

#pragma region DirectionalLightComponent
		if (entity.HasComponent<DirectionalLightComponent>())
		{
			out << YAML::Key << "DirectionalLightComponent";
			out << YAML::BeginMap; // DirectionalLightComponent

			auto& directionalLightComponent = entity.GetComponent<DirectionalLightComponent>();
			out << YAML::Key << "Color" << YAML::Value << directionalLightComponent.Color;
			out << YAML::Key << "Intensity" << YAML::Value << directionalLightComponent.Intensity;

			out << YAML::EndMap; // DirectionalLightComponent
		}
#pragma endregion

#pragma region RigidbodyComponent
		if (entity.HasComponent<RigidbodyComponent>())
		{
			out << YAML::Key << "RigidbodyComponent";
			out << YAML::BeginMap; // RigidbodyComponent

			auto& rb = entity.GetComponent<RigidbodyComponent>();
			out << YAML::Key << "BodyType" << YAML::Value << (int)rb.Type;
			out << YAML::Key << "Layer" << YAML::Value << (int)rb.Layer;
			out << YAML::Key << "Mass" << YAML::Value << rb.Mass;
			out << YAML::Key << "LinearDamping" << YAML::Value << rb.LinearDamping;
			out << YAML::Key << "AngularDamping" << YAML::Value << rb.AngularDamping;
			out << YAML::Key << "GravityFactor" << YAML::Value << rb.GravityFactor;
			out << YAML::Key << "FixedRotation" << YAML::Value << rb.FixedRotation;

			out << YAML::EndMap; // RigidbodyComponent
		}
#pragma endregion

#pragma region BoxColliderComponent
		if (entity.HasComponent<BoxColliderComponent>())
		{

			out << YAML::Key << "BoxColliderComponent";
			out << YAML::BeginMap; // BoxColliderComponent

			auto& bc = entity.GetComponent<BoxColliderComponent>();
			out << YAML::Key << "HalfExtents" << YAML::Value << bc.HalfExtents;
			out << YAML::Key << "IsTrigger" << YAML::Value << bc.IsTrigger;

			out << YAML::Key << "Material" << YAML::Value;
			out << YAML::BeginMap; // Material

				out << YAML::Key << "Density" << YAML::Value << bc.Material.Density;
				out << YAML::Key << "Friction" << YAML::Value << bc.Material.Friction;
				out << YAML::Key << "Restitution" << YAML::Value << bc.Material.Restitution;


			out << YAML::EndMap; // Material

			out << YAML::Key << "Offset" << YAML::Value << bc.Offset;


			out << YAML::EndMap; // BoxColliderComponent

		}
#pragma endregion

#pragma region SphereColliderComponent
		if (entity.HasComponent<SphereColliderComponent>())
		{

			out << YAML::Key << "SphereColliderComponent";
			out << YAML::BeginMap; // SphereColliderComponent

			auto& scc = entity.GetComponent<SphereColliderComponent>();
			out << YAML::Key << "IsTrigger" << YAML::Value << scc.IsTrigger;
			
			out << YAML::Key << "Material" << YAML::Value;
			out << YAML::BeginMap; // Material

				out << YAML::Key << "Density" << YAML::Value << scc.Material.Density;
				out << YAML::Key << "Friction" << YAML::Value << scc.Material.Friction;
				out << YAML::Key << "Restitution" << YAML::Value << scc.Material.Restitution;


			out << YAML::EndMap; // Material
			
			out << YAML::Key << "Offset" << YAML::Value << scc.Offset;
			out << YAML::Key << "Radius" << YAML::Value << scc.Radius;


			out << YAML::EndMap; // SphereColliderComponent

		}
#pragma endregion

#pragma region CapsuleColliderComponent
		if (entity.HasComponent<CapsuleColliderComponent>())
		{

			out << YAML::Key << "CapsuleColliderComponent";
			out << YAML::BeginMap; // CapsuleColliderComponent

			auto& ccc = entity.GetComponent<CapsuleColliderComponent>();
			out << YAML::Key << "HalfHeight"	<< YAML::Value << ccc.HalfHeight;
			out << YAML::Key << "IsTrigger"		<< YAML::Value << ccc.IsTrigger;

			out << YAML::Key << "Material" << YAML::Value;
			out << YAML::BeginMap; // Material

				out << YAML::Key << "Density"		<< YAML::Value << ccc.Material.Density;
				out << YAML::Key << "Friction"		<< YAML::Value << ccc.Material.Friction;
				out << YAML::Key << "Restitution"	<< YAML::Value << ccc.Material.Restitution;


			out << YAML::EndMap; // Material

			out << YAML::Key << "Offset"		<< YAML::Value << ccc.Offset;
			out << YAML::Key << "Radius"		<< YAML::Value << ccc.Radius;
				

			out << YAML::EndMap; // CapsuleColliderComponent

		}
#pragma endregion

#pragma region MeshColliderComponent
		if (entity.HasComponent<MeshColliderComponent>())
		{

			out << YAML::Key << "MeshColliderComponent";
			out << YAML::BeginMap; // MeshColliderComponent

			auto& mcc = entity.GetComponent<MeshColliderComponent>();
			out << YAML::Key << "MeshHandle"		<< YAML::Value << mcc.Mesh;

			out << YAML::Key << "Convex"			<< YAML::Value << mcc.Convex;
			out << YAML::Key << "IsTrigger"			<< YAML::Value << mcc.IsTrigger;

			out << YAML::Key << "Material" << YAML::Value;
			out << YAML::BeginMap; // Material

				out << YAML::Key << "Density"		<< YAML::Value << mcc.Material.Density;
				out << YAML::Key << "Friction"		<< YAML::Value << mcc.Material.Friction;
				out << YAML::Key << "Restitution"	<< YAML::Value << mcc.Material.Restitution;


			out << YAML::EndMap; // Material

			out << YAML::Key << "Offset"			<< YAML::Value << mcc.Offset;


			out << YAML::EndMap; // MeshColliderComponent

		}
#pragma endregion

#pragma region TextComponent
		if (entity.HasComponent<TextComponent>())
		{
			out << YAML::Key << "TextComponent";
			out << YAML::BeginMap; // TextComponent

			auto& textComponent = entity.GetComponent<TextComponent>();
			out << YAML::Key << "TextString" << YAML::Value << textComponent.TextString;
			// TODO: Font
			out << YAML::Key << "Kerning" << YAML::Value << textComponent.Kerning;
			out << YAML::Key << "LineSpacing" << YAML::Value << textComponent.LineSpacing;
			out << YAML::Key << "Color" << YAML::Value << textComponent.Color;

			out << YAML::EndMap; // TextComponent
		}
#pragma endregion

		out << YAML::EndMap;	// Entity


	}

	SceneSerializer::SceneSerializer(const Ref<Scene>& scene)
		: m_scene(scene) {}

	bool SceneSerializer::Serialize(const std::filesystem::path& filepath)
	{

		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Scene" << YAML::Value << Project::GetRelativePath(filepath.string()).string();
		out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;

		for (auto entityID : m_scene->m_registry.view<entt::entity>())
		{
			Entity entity = { entityID, m_scene.get() };
			if (!entity)
			{
				continue;
			}

			SerializeEntity(out, entity);
		
		}

		out << YAML::EndSeq;
		out << YAML::EndMap;

		if (!out.good())
		{
			UG_CORE_ERROR("Failed to save scene '{0}': {1}", filepath.string(), out.GetLastError());
			return false;
		}

		// Written beside the scene, then renamed over it, so a failed save leaves the old file.
		std::filesystem::path tempPath = filepath;
		tempPath += ".tmp";

		std::ofstream fout(tempPath);
		fout << out.c_str();
		fout.close();

		std::error_code error;
		if (fout.fail())
		{
			UG_CORE_ERROR("Failed to save scene '{0}': couldn't write '{1}'", filepath.string(), tempPath.string());
			std::filesystem::remove(tempPath, error);
			return false;
		}

		std::filesystem::rename(tempPath, filepath, error);
		if (error)
		{
			UG_CORE_ERROR("Failed to save scene '{0}': {1}", filepath.string(), error.message());
			std::filesystem::remove(tempPath, error);
			return false;
		}

		return true;

	}

	void SceneSerializer::SerializeRuntime(const std::filesystem::path& filepath)
	{
		
		// Not implemented
		UG_CORE_ASSERT(false);

	}

	bool SceneSerializer::DeSerialize(const std::filesystem::path& filepath)
	{

		YAML::Node data;
		try
		{
			data = YAML::LoadFile(filepath.string());
		}
		// YAML::Exception also covers YAML::BadFile, thrown for a missing file.
		catch (const YAML::Exception& e)
		{
			UG_CORE_ERROR("Failed to load .uge file {0}\n	{1}", filepath.string(), e.what());
			return false;
		}
		// The entity being read, so an error can name it.
		uint64_t currentEntityID = 0;
		std::string currentEntityName;

		try
		{
			if (!data["Scene"])
			{
				return false;
			}


			std::string sceneName = data["Scene"].as<std::string>();
			UG_CORE_TRACE("Deserializing scene '{0}'", sceneName);

			m_scene->SetName(sceneName);

			auto entities = data["Entities"];
			if (entities)
			{

				for (auto entity : entities)
				{
					uint64_t uuid = entity["Entity"].as<uint64_t>();
					currentEntityID = uuid;

					std::string name;
#pragma region TagComponent
					auto ytgc = entity["TagComponent"];
					if (ytgc)
					{
						name = ytgc["Tag"].as<std::string>();
					}
#pragma endregion

					UG_CORE_TRACE("Deserialized entity with ID {0} and name {1}", uuid, name);

					currentEntityName = name;
					Entity deserializedEntity = m_scene->CreateEntityWithUUID(uuid, name);

#pragma region TransformComponent
					auto ytc = entity["TransformComponent"];
					if (ytc)
					{

						auto& tc = deserializedEntity.GetComponent<TransformComponent>();
						tc.Translation = ytc["Translation"].as<glm::vec3>();
						tc.Rotation = ytc["Rotation"].as<glm::vec3>();
						tc.Scale = ytc["Scale"].as<glm::vec3>();

					}
#pragma endregion

#pragma region CameraComponent
					auto ycc = entity["CameraComponent"];
					if (ycc)
					{
						UG_CORE_TRACE("Deserializing Camera Component");
						auto& cc = deserializedEntity.AddComponent<CameraComponent>();

						auto& cameraProps = ycc["Camera"];
						cc.Cam.SetProjectionType((SceneCamera::ProjectionType)cameraProps["ProjectionType"].as<int>());

						cc.Cam.SetPerspVerticalFOV(cameraProps["PerspectiveFOV"].as<float>());
						cc.Cam.SetPerspNearClip(cameraProps["PerspectiveNear"].as<float>());
						cc.Cam.SetPerspFarClip(cameraProps["PerspectiveFar"].as<float>());

						cc.Cam.SetOrthoSize(cameraProps["OrthographicSize"].as<float>());
						cc.Cam.SetOrthoNearClip(cameraProps["OrthographicNear"].as<float>());
						cc.Cam.SetOrthoFarClip(cameraProps["OrthographicFar"].as<float>());

						ReadBool(ycc, "Primary", cc.Primary);
						ReadBool(ycc, "FixedAspectRatio", cc.FixedAspectRatio);
					}
#pragma endregion

#pragma region ScriptComponent
					auto ysc = entity["ScriptComponent"];
					if (ysc)
					{
						UG_CORE_TRACE("Deserializing Script Component");

						auto& sc = deserializedEntity.AddComponent<ScriptComponent>();

						sc.ClassName = ysc["ClassName"].as<std::string>();

						// Kept even without the class, under the file's name and type, so saving
						// the scene again writes them back.
						auto scriptFields = ysc["ScriptFields"];
						ScriptFieldMap* entityFields = scriptFields ? ScriptEngine::GetScriptFieldMap(deserializedEntity.GetUUID()) : nullptr;
						if (entityFields)
						{
							Ref<ScriptClass> entityClass = ScriptEngine::GetEntityClass(sc.ClassName);

							for (auto scriptField : scriptFields)
							{
								std::string name = scriptField["Name"].as<std::string>();
								std::string typeString = scriptField["Type"].as<std::string>();
								ScriptFieldType type = Utils::ScriptFieldTypeFromString(typeString);

								// A type the engine doesn't know reads as None, which is skipped.
								if (!IsSerializableFieldType(type))
								{
									continue;
								}

								ScriptField field;
								field.Name = name;
								field.Type = type;

								if (entityClass)
								{
									// A value the class can't take any more is dropped, and the field
									// keeps its default: the field is gone, or its type changed.
									auto it = entityClass->GetFields().find(name);
									if (it == entityClass->GetFields().end())
									{
										UG_CORE_WARN("{0} on '{1}' no longer has a field {2}, so its saved value is dropped",
											sc.ClassName, deserializedEntity.GetName(), name);
										continue;
									}
									if (it->second.Type != type)
									{
										UG_CORE_WARN("{0}.{1} on '{2}' is now {3} but was saved as {4}, so its saved value is dropped",
											sc.ClassName, name, deserializedEntity.GetName(),
											Utils::ScriptFieldTypeToString(it->second.Type), typeString);
										continue;
									}
									field = it->second;
								}

								ScriptFieldInstance& fieldInstance = (*entityFields)[name];
								fieldInstance.Field = field;

								switch (type)
								{
									READ_SCRIPT_FIELD(Float, float);
									READ_SCRIPT_FIELD(Double, double);
									READ_SCRIPT_FIELD(Bool, bool);
									READ_SCRIPT_FIELD(Byte, int8_t);
									READ_SCRIPT_FIELD(Short, int16_t);
									READ_SCRIPT_FIELD(Int, int32_t);
									READ_SCRIPT_FIELD(Long, int64_t);
									READ_SCRIPT_FIELD(UByte, uint8_t);
									READ_SCRIPT_FIELD(UShort, uint16_t);
									READ_SCRIPT_FIELD(UInt, uint32_t);
									READ_SCRIPT_FIELD(ULong, uint64_t);
									READ_SCRIPT_FIELD(Vector2, glm::vec2);
									READ_SCRIPT_FIELD(Vector3, glm::vec3);
									READ_SCRIPT_FIELD(Vector4, glm::vec4);
									READ_SCRIPT_FIELD(Entity, UUID);
									case ScriptFieldType::Char:
									{
										// The text's first character, or 0 for empty text.
										const std::string text = scriptField["Data"].as<std::string>();
										uint32_t character = 0;
										if (!text.empty())
										{
											size_t offset = 0;
											character = Utf8::DecodeNext(text, offset);
										}
										if (character > 0xFFFF)
										{
											UG_CORE_WARN("{0} on '{1}' was saved as U+{2:X}, which doesn't fit in a C# char, so it reads as U+FFFD",
												name, deserializedEntity.GetName(), character);
											character = Utf8::ReplacementCharacter;
										}
										fieldInstance.SetValue((uint16_t)character);
										break;
									}
									case ScriptFieldType::String:
										fieldInstance.SetString(scriptField["Data"].as<std::string>());
										break;
								}
							}
						}

					}
#pragma endregion

#pragma region SpriteRendererComponent
					auto ysrc = entity["SpriteRendererComponent"];
					if (ysrc)
					{
						UG_CORE_TRACE("Deserializing Sprite Renderer Component");

						auto& src = deserializedEntity.AddComponent<SpriteRendererComponent>();
						src.Color = ysrc["Color"].as<glm::vec4>();

						if (ysrc["TextureHandle"])
						{
							src.Texture = ysrc["TextureHandle"].as<AssetHandle>();
						}
						if (ysrc["TilingFactor"])
						{
							src.TilingFactor = ysrc["TilingFactor"].as<float>();

						}

					}
#pragma endregion

#pragma region MeshComponent
					auto ymc = entity["MeshComponent"];
					if (ymc)
					{
						UG_CORE_TRACE("Deserializing Mesh Component");

						AssetHandle meshAsset = ymc["MeshHandle"] ? ymc["MeshHandle"].as<AssetHandle>() : AssetHandle(0);
						// std::filesystem::path path = Project::GetAssetFileSystemPath(meshPath);
						deserializedEntity.AddComponent<MeshComponent>(meshAsset);
					}
#pragma endregion

#pragma region SkyLightComponent
					auto yslc = entity["SkyLightComponent"];
					if (yslc)
					{
						UG_CORE_TRACE("Deserializing Sky Light Component");

						auto& src = deserializedEntity.AddComponent<SkyLightComponent>();

						if (yslc["EnvironmentHandle"])
						{
							src.Environment = yslc["EnvironmentHandle"].as<AssetHandle>();
						}
						if (yslc["Intensity"])
						{
							src.Intensity = yslc["Intensity"].as<float>();
						}
					}
#pragma endregion

#pragma region DirectionalLightComponent
					auto ydlc = entity["DirectionalLightComponent"];
					if (ydlc)
					{
						UG_CORE_TRACE("Deserializing Directional Light Component");

						auto& src = deserializedEntity.AddComponent<DirectionalLightComponent>();

						if (ydlc["Color"])
						{
							src.Color = ydlc["Color"].as<glm::vec3>();
						}
						if (ydlc["Intensity"])
						{
							src.Intensity = ydlc["Intensity"].as<float>();
						}
					}
#pragma endregion


#pragma region RigidbodyComponent
					auto yrb = entity["RigidbodyComponent"];
					if (yrb)
					{
						UG_CORE_TRACE("Deserializing Rigidbody Component");

						auto& rb = deserializedEntity.AddComponent<RigidbodyComponent>();
						if (yrb["BodyType"])			rb.Type = (BodyType)yrb["BodyType"].as<int>();
						if (yrb["Layer"])				rb.Layer = (PhysicsLayer)yrb["Layer"].as<int>();
						if (yrb["Mass"])				rb.Mass = yrb["Mass"].as<float>();
						if (yrb["LinearDamping"])		rb.LinearDamping = yrb["LinearDamping"].as<float>();
						if (yrb["AngularDamping"])		rb.AngularDamping = yrb["AngularDamping"].as<float>();
						if (yrb["GravityFactor"])		rb.GravityFactor = yrb["GravityFactor"].as<float>();

						ReadBool(yrb, "FixedRotation", rb.FixedRotation);

					}
#pragma endregion

#pragma region BoxColliderComponent
					auto ybcc = entity["BoxColliderComponent"];
					if (ybcc)
					{
						auto& bc = deserializedEntity.AddComponent<BoxColliderComponent>();
						if (ybcc["HalfExtents"])					bc.HalfExtents = ybcc["HalfExtents"].as<glm::vec3>();

						ReadBool(ybcc, "IsTrigger", bc.IsTrigger);

						if (ybcc["Offset"])							bc.Offset = ybcc["Offset"].as<glm::vec3>();

						if (ybcc["Material"])
						{
							PhysicsMaterial material;
							auto& ybccm = ybcc["Material"];
							if (ybccm["Density"])					material.Density = ybccm["Density"].as<float>();
							if (ybccm["Friction"])					material.Friction = ybccm["Friction"].as<float>();
							if (ybccm["Restitution"])				material.Restitution = ybccm["Restitution"].as<float>();

							bc.Material = material;
						}


					}
#pragma endregion

#pragma region SphereColliderComponent
					auto yscc = entity["SphereColliderComponent"];
					if (yscc)
					{
						auto& scc = deserializedEntity.AddComponent<SphereColliderComponent>();
						ReadBool(yscc, "IsTrigger", scc.IsTrigger);
						if (yscc["Offset"])							scc.Offset = yscc["Offset"].as<glm::vec3>();
						if (yscc["Radius"])							scc.Radius = yscc["Radius"].as<float>();


						if (yscc["Material"])
						{
							PhysicsMaterial material;
							auto& ysccm = yscc["Material"];
							if (ysccm["Density"])					material.Density = ysccm["Density"].as<float>();
							if (ysccm["Friction"])					material.Friction = ysccm["Friction"].as<float>();
							if (ysccm["Restitution"])				material.Restitution = ysccm["Restitution"].as<float>();

							scc.Material = material;
						}

					}
#pragma endregion

#pragma region CapsuleColliderComponent
					auto yccc = entity["CapsuleColliderComponent"];
					if (yccc)
					{

						auto& ccc = deserializedEntity.AddComponent<CapsuleColliderComponent>();
						if (yccc["HalfHeight"])						ccc.HalfHeight = yccc["HalfHeight"].as<float>();
						ReadBool(yccc, "IsTrigger", ccc.IsTrigger);
						if (yccc["Offset"])							ccc.Offset = yccc["Offset"].as<glm::vec3>();
						if (yccc["Radius"])							ccc.Radius = yccc["Radius"].as<float>();

						if (yccc["Material"])
						{
							PhysicsMaterial material;
							auto& ysccm = yccc["Material"];
							if (ysccm["Density"])					material.Density = ysccm["Density"].as<float>();
							if (ysccm["Friction"])					material.Friction = ysccm["Friction"].as<float>();
							if (ysccm["Restitution"])				material.Restitution = ysccm["Restitution"].as<float>();

							ccc.Material = material;
						}

					}
#pragma endregion

#pragma region MeshColliderComponent
					auto ymcc = entity["MeshColliderComponent"];
					if (ymcc)
					{

						auto& mcc = deserializedEntity.AddComponent<MeshColliderComponent>();
						ReadBool(ymcc, "Convex", mcc.Convex);
						ReadBool(ymcc, "IsTrigger", mcc.IsTrigger);
						if (ymcc["MeshHandle"])						mcc.Mesh = ymcc["MeshHandle"].as<AssetHandle>();

						if (ymcc["Material"])
						{
							PhysicsMaterial material;
							auto& ysccm = ymcc["Material"];
							if (ysccm["Density"])					material.Density = ysccm["Density"].as<float>();
							if (ysccm["Friction"])					material.Friction = ysccm["Friction"].as<float>();
							if (ysccm["Restitution"])				material.Restitution = ysccm["Restitution"].as<float>();

							mcc.Material = material;
						}
						if (ymcc["Offset"])							mcc.Offset = ymcc["Offset"].as<glm::vec3>();

					}
#pragma endregion

#pragma region TextComponent
					auto ytec = entity["TextComponent"];
					if (ytec)
					{
						UG_CORE_TRACE("Deserializing Text Component");

						auto& src = deserializedEntity.AddComponent<TextComponent>();
						src.TextString = ytec["TextString"].as<std::string>();

						src.Kerning = ytec["Kerning"].as<float>();
						src.LineSpacing = ytec["LineSpacing"].as<float>();

						src.Color = ytec["Color"].as<glm::vec4>();
						// src.Font = ; // TODO

					}
#pragma endregion

				}

			}
		}
		// std::exception also covers YAML::Exception and anything the component code throws.
		catch (const std::exception& e)
		{
			UG_CORE_ERROR("Failed to deserialize scene '{0}' at entity {1} ('{2}'):\n    {3}",
				filepath.string(), currentEntityID, currentEntityName, e.what());
			return false;
		}

		return true;
	}

	bool SceneSerializer::DeSerializeRuntime(const std::filesystem::path& filepath)
	{


		// Not implemented
		UG_CORE_ASSERT(false);
		return false;
	}

}
