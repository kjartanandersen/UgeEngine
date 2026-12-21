#include <ugpch.h>
#include "SceneSerializer.h"

#include "Uge/Core/FileSystem.h"
#include "Uge/Core/Utf8.h"
#include "Uge/Scene/Entity.h"
#include "Uge/Scene/Components.h"
#include "Uge/Scripting/ScriptEngine.h"

#include "Uge/Project/Project.h"

#include <fstream>
#include <type_traits>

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

	// Reads a bool stored under `key`. Takes any spelling yaml-cpp knows, and 1 or 0.
	// Anything else keeps `out` and warns, rather than failing the whole scene.
	static void ReadBool(const YAML::Node& value, const char* key, bool& out)
	{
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

#pragma region Script fields

	// The values of a script's public fields. They live in ScriptEngine, keyed by the entity's
	// UUID, and are written from there rather than from the class, so they are kept even when
	// the class isn't loaded.
	static void WriteScriptFields(YAML::Emitter& out, const ScriptComponent& scriptComponent, Entity entity)
	{
		Ref<ScriptClass> entityClass = ScriptEngine::GetEntityClass(scriptComponent.ClassName);
		ScriptFieldMap* entityFields = ScriptEngine::GetScriptFieldMap(entity.GetUUID());

		if (!entityFields || entityFields->empty())
		{
			return;
		}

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

	// Reads the values WriteScriptFields wrote. They are kept even without the class, under
	// the file's name and type, so saving the scene again writes them back.
	static void ReadScriptFields(const YAML::Node& componentNode, const ScriptComponent& scriptComponent, Entity entity)
	{
		const YAML::Node scriptFields = componentNode["ScriptFields"];
		ScriptFieldMap* entityFields = scriptFields ? ScriptEngine::GetScriptFieldMap(entity.GetUUID()) : nullptr;
		if (!entityFields)
		{
			return;
		}

		Ref<ScriptClass> entityClass = ScriptEngine::GetEntityClass(scriptComponent.ClassName);

		for (const auto& scriptField : scriptFields)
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
						scriptComponent.ClassName, entity.GetName(), name);
					continue;
				}
				if (it->second.Type != type)
				{
					UG_CORE_WARN("{0}.{1} on '{2}' is now {3} but was saved as {4}, so its saved value is dropped",
						scriptComponent.ClassName, name, entity.GetName(),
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
							name, entity.GetName(), character);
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

#pragma endregion

	namespace
	{

		// The fields of T that a scene file stores. Each specialization, other than one derived
		// from NotSaved, has
		//
		//     template<typename Archive> static void Visit(Archive& ar, T& value)
		//
		// which calls ar(key, field) once per field, in file order, and ar.Map(key, field) for
		// a field with fields of its own. The same Visit writes the fields (FieldWriter) and
		// reads them (FieldReader), so a field can't be written under one key and read under
		// another. A specialization for a component also has Key, the name of the component's
		// map in the entity.
		//
		// There is no generic definition. A type in AllComponents without a specialization
		// fails to compile in IsSaved, with "an undefined class is not allowed as an argument
		// to compiler intrinsic type trait '__is_base_of'".
		template<typename T>
		struct SavedFields;

		// How many values a saved enum has. They have to start at 0 and have no gaps. An enum
		// without a specialization fails to compile in FieldReader.
		template<typename T>
		struct SavedEnum;

		template<>
		struct SavedEnum<SceneCamera::ProjectionType> { static constexpr int Count = (int)SceneCamera::ProjectionType::Orthographic + 1; };

		template<>
		struct SavedEnum<BodyType> { static constexpr int Count = (int)BodyType::Dynamic + 1; };

		template<>
		struct SavedEnum<PhysicsLayer> { static constexpr int Count = (int)PhysicsLayer::Count; };

		// The base of the specialization for a component type that scene files don't store.
		struct NotSaved {};

		template<typename T>
		constexpr bool IsSaved = !std::is_base_of_v<NotSaved, SavedFields<T>>;

		// Writes each field it is given as a key and a value, into the map the emitter has open.
		class FieldWriter
		{
		public:
			static constexpr bool Reading = false;

			FieldWriter(YAML::Emitter& out, Entity entity)
				: m_out(out), m_entity(entity) {}

			template<typename T>
			void operator()(const char* key, T& value)
			{
				m_out << YAML::Key << key << YAML::Value;
				if constexpr (std::is_enum_v<T>)
				{
					m_out << (int)value;
				}
				else
				{
					m_out << value;
				}
			}

			template<typename T>
			void Map(const char* key, T& value)
			{
				m_out << YAML::Key << key << YAML::Value << YAML::BeginMap;
				SavedFields<T>::Visit(*this, value);
				m_out << YAML::EndMap;
			}

			void ScriptFields(ScriptComponent& component) { WriteScriptFields(m_out, component, m_entity); }

		private:
			YAML::Emitter& m_out;
			Entity m_entity;
		};

		// Reads each field it is given from a map node. A field whose key is missing keeps the
		// value it has, which for a component just added is its default. A value of the wrong
		// type throws, and the scene fails to load. A bool that can't be read, or a number that
		// isn't a value of its enum, warns instead and keeps its value.
		class FieldReader
		{
		public:
			static constexpr bool Reading = true;

			FieldReader(const YAML::Node& node, Entity entity)
				: m_node(node), m_entity(entity) {}

			template<typename T>
			void operator()(const char* key, T& value)
			{
				const YAML::Node node = m_node[key];
				if (!node)
				{
					return;
				}

				if constexpr (std::is_same_v<T, bool>)
				{
					ReadBool(node, key, value);
				}
				else if constexpr (std::is_enum_v<T>)
				{
					const int number = node.as<int>();
					if (number < 0 || number >= SavedEnum<T>::Count)
					{
						UG_CORE_WARN("SceneSerializer: {0} on '{1}' is {2}, but it goes from 0 to {3}; keeping {4}",
							key, m_entity.GetName(), number, SavedEnum<T>::Count - 1, (int)value);
						return;
					}
					value = (T)number;
				}
				else
				{
					value = node.as<T>();
				}
			}

			template<typename T>
			void Map(const char* key, T& value)
			{
				if (const YAML::Node node = m_node[key])
				{
					FieldReader reader(node, m_entity);
					SavedFields<T>::Visit(reader, value);
				}
			}

			void ScriptFields(ScriptComponent& component) { ReadScriptFields(m_node, component, m_entity); }

		private:
			// Const, so a lookup can't add the key it looks for.
			const YAML::Node m_node;
			Entity m_entity;
		};

		template<>
		struct SavedFields<TagComponent>
		{
			static constexpr const char* Key = "TagComponent";

			template<typename Archive>
			static void Visit(Archive& ar, TagComponent& tag)
			{
				ar("Tag", tag.Tag);
			}
		};

		template<>
		struct SavedFields<TransformComponent>
		{
			static constexpr const char* Key = "TransformComponent";

			template<typename Archive>
			static void Visit(Archive& ar, TransformComponent& transform)
			{
				ar("Translation", transform.Translation);
				ar("Rotation", transform.Rotation);
				ar("Scale", transform.Scale);
			}
		};

		template<>
		struct SavedFields<SpriteRendererComponent>
		{
			static constexpr const char* Key = "SpriteRendererComponent";

			template<typename Archive>
			static void Visit(Archive& ar, SpriteRendererComponent& sprite)
			{
				ar("Color", sprite.Color);
				ar("TextureHandle", sprite.Texture);
				ar("TilingFactor", sprite.TilingFactor);
			}
		};

		template<>
		struct SavedFields<SceneCamera>
		{
			// The camera's settings are behind setters, each of which recomputes the
			// projection, so they go through copies.
			template<typename Archive>
			static void Visit(Archive& ar, SceneCamera& camera)
			{
				SceneCamera::ProjectionType projectionType = camera.GetProjectionType();
				float perspectiveFOV = camera.GetPerspVerticalFOV();
				float perspectiveNear = camera.GetPerspNearClip();
				float perspectiveFar = camera.GetPerspFarClip();
				float orthographicSize = camera.GetOrthoSize();
				float orthographicNear = camera.GetOrthoNearClip();
				float orthographicFar = camera.GetOrthoFarClip();

				ar("ProjectionType", projectionType);
				ar("PerspectiveFOV", perspectiveFOV);
				ar("PerspectiveNear", perspectiveNear);
				ar("PerspectiveFar", perspectiveFar);
				ar("OrthographicSize", orthographicSize);
				ar("OrthographicNear", orthographicNear);
				ar("OrthographicFar", orthographicFar);

				if constexpr (Archive::Reading)
				{
					camera.SetProjectionType(projectionType);
					camera.SetPerspVerticalFOV(perspectiveFOV);
					camera.SetPerspNearClip(perspectiveNear);
					camera.SetPerspFarClip(perspectiveFar);
					camera.SetOrthoSize(orthographicSize);
					camera.SetOrthoNearClip(orthographicNear);
					camera.SetOrthoFarClip(orthographicFar);
				}
			}
		};

		template<>
		struct SavedFields<CameraComponent>
		{
			static constexpr const char* Key = "CameraComponent";

			template<typename Archive>
			static void Visit(Archive& ar, CameraComponent& camera)
			{
				ar.Map("Camera", camera.Cam);
				ar("Primary", camera.Primary);
				ar("FixedAspectRatio", camera.FixedAspectRatio);
			}
		};

		template<>
		struct SavedFields<ScriptComponent>
		{
			static constexpr const char* Key = "ScriptComponent";

			template<typename Archive>
			static void Visit(Archive& ar, ScriptComponent& script)
			{
				// Before the fields: reading them looks the class up by its name.
				ar("ClassName", script.ClassName);
				ar.ScriptFields(script);
			}
		};

		template<>
		struct SavedFields<MeshComponent>
		{
			static constexpr const char* Key = "MeshComponent";

			template<typename Archive>
			static void Visit(Archive& ar, MeshComponent& mesh)
			{
				ar("MeshHandle", mesh.Mesh);
			}
		};

		// Not saved: Bind<T>() sets it from C++ code, and a file has no way to name the type.
		template<>
		struct SavedFields<NativeScriptComponent> : NotSaved {};

		template<>
		struct SavedFields<TextComponent>
		{
			static constexpr const char* Key = "TextComponent";

			// The font isn't saved; a loaded text component uses the default font.
			template<typename Archive>
			static void Visit(Archive& ar, TextComponent& text)
			{
				ar("TextString", text.TextString);
				ar("Kerning", text.Kerning);
				ar("LineSpacing", text.LineSpacing);
				ar("Color", text.Color);
			}
		};

		template<>
		struct SavedFields<SkyLightComponent>
		{
			static constexpr const char* Key = "SkyLightComponent";

			template<typename Archive>
			static void Visit(Archive& ar, SkyLightComponent& skyLight)
			{
				ar("EnvironmentHandle", skyLight.Environment);
				ar("Intensity", skyLight.Intensity);
			}
		};

		template<>
		struct SavedFields<DirectionalLightComponent>
		{
			static constexpr const char* Key = "DirectionalLightComponent";

			template<typename Archive>
			static void Visit(Archive& ar, DirectionalLightComponent& light)
			{
				ar("Color", light.Color);
				ar("Intensity", light.Intensity);
			}
		};

		template<>
		struct SavedFields<RigidbodyComponent>
		{
			static constexpr const char* Key = "RigidbodyComponent";

			template<typename Archive>
			static void Visit(Archive& ar, RigidbodyComponent& body)
			{
				ar("BodyType", body.Type);
				ar("Layer", body.Layer);
				ar("Mass", body.Mass);
				ar("LinearDamping", body.LinearDamping);
				ar("AngularDamping", body.AngularDamping);
				ar("GravityFactor", body.GravityFactor);
				ar("FixedRotation", body.FixedRotation);
			}
		};

		template<>
		struct SavedFields<PhysicsMaterial>
		{
			template<typename Archive>
			static void Visit(Archive& ar, PhysicsMaterial& material)
			{
				ar("Density", material.Density);
				ar("Friction", material.Friction);
				ar("Restitution", material.Restitution);
			}
		};

		template<>
		struct SavedFields<BoxColliderComponent>
		{
			static constexpr const char* Key = "BoxColliderComponent";

			template<typename Archive>
			static void Visit(Archive& ar, BoxColliderComponent& box)
			{
				ar("HalfExtents", box.HalfExtents);
				ar("IsTrigger", box.IsTrigger);
				ar.Map("Material", box.Material);
				ar("Offset", box.Offset);
			}
		};

		template<>
		struct SavedFields<SphereColliderComponent>
		{
			static constexpr const char* Key = "SphereColliderComponent";

			template<typename Archive>
			static void Visit(Archive& ar, SphereColliderComponent& sphere)
			{
				ar("IsTrigger", sphere.IsTrigger);
				ar.Map("Material", sphere.Material);
				ar("Offset", sphere.Offset);
				ar("Radius", sphere.Radius);
			}
		};

		template<>
		struct SavedFields<CapsuleColliderComponent>
		{
			static constexpr const char* Key = "CapsuleColliderComponent";

			template<typename Archive>
			static void Visit(Archive& ar, CapsuleColliderComponent& capsule)
			{
				ar("HalfHeight", capsule.HalfHeight);
				ar("IsTrigger", capsule.IsTrigger);
				ar.Map("Material", capsule.Material);
				ar("Offset", capsule.Offset);
				ar("Radius", capsule.Radius);
			}
		};

		template<>
		struct SavedFields<MeshColliderComponent>
		{
			static constexpr const char* Key = "MeshColliderComponent";

			template<typename Archive>
			static void Visit(Archive& ar, MeshColliderComponent& collider)
			{
				ar("MeshHandle", collider.Mesh);
				ar("Convex", collider.Convex);
				ar("IsTrigger", collider.IsTrigger);
				ar.Map("Material", collider.Material);
				ar("Offset", collider.Offset);
			}
		};

		// The component types an entity's map can hold: its tag, then AllComponents in order.
		template<typename... Component>
		ComponentGroup<TagComponent, Component...> WithTag(ComponentGroup<Component...>);
		using SavedComponents = decltype(WithTag(AllComponents{}));

		template<typename T>
		constexpr const char* KeyOf()
		{
			if constexpr (IsSaved<T>)
			{
				return SavedFields<T>::Key;
			}
			else
			{
				return nullptr;
			}
		}

		constexpr bool SameKey(const char* a, const char* b)
		{
			while (*a != '\0' && *a == *b)
			{
				a++;
				b++;
			}
			return *a == *b;
		}

		// Whether every saved component type has a key of its own, other than "Entity", which
		// holds the UUID.
		template<typename... Component>
		constexpr bool KeysAreUnique(ComponentGroup<Component...>)
		{
			const char* keys[] = { KeyOf<Component>()... };
			constexpr size_t count = sizeof...(Component);
			for (size_t i = 0; i < count; i++)
			{
				if (keys[i] == nullptr)
				{
					continue;
				}
				if (SameKey(keys[i], "Entity"))
				{
					return false;
				}
				for (size_t j = i + 1; j < count; j++)
				{
					if (keys[j] != nullptr && SameKey(keys[i], keys[j]))
					{
						return false;
					}
				}
			}
			return true;
		}

		static_assert(KeysAreUnique(SavedComponents{}),
			"Two component types are saved under the same key, or one under \"Entity\".");

		template<typename T>
		void WriteComponent(YAML::Emitter& out, Entity entity)
		{
			if constexpr (IsSaved<T>)
			{
				if (!entity.HasComponent<T>())
				{
					return;
				}

				out << YAML::Key << SavedFields<T>::Key << YAML::Value << YAML::BeginMap;
				FieldWriter writer(out, entity);
				SavedFields<T>::Visit(writer, entity.GetComponent<T>());
				out << YAML::EndMap;
			}
		}

		template<typename T>
		void ReadComponent(const YAML::Node& entityNode, Entity entity)
		{
			if constexpr (IsSaved<T>)
			{
				const YAML::Node node = entityNode[SavedFields<T>::Key];
				if (!node)
				{
					return;
				}

				// Every entity is created with a transform.
				T& component = entity.HasComponent<T>() ? entity.GetComponent<T>() : entity.AddComponent<T>();
				FieldReader reader(node, entity);
				SavedFields<T>::Visit(reader, component);
			}
		}

		template<typename... Component>
		void WriteComponents(ComponentGroup<Component...>, YAML::Emitter& out, Entity entity)
		{
			(WriteComponent<Component>(out, entity), ...);
		}

		template<typename... Component>
		void ReadComponents(ComponentGroup<Component...>, const YAML::Node& entityNode, Entity entity)
		{
			(ReadComponent<Component>(entityNode, entity), ...);
		}

	}

	static void SerializeEntity(YAML::Emitter& out, Entity entity)
	{
		UG_CORE_ASSERT(entity.HasComponent<IDComponent>());

		out << YAML::BeginMap;	// Entity
		out << YAML::Key << "Entity" << YAML::Value << entity.GetUUID();
		WriteComponents(SavedComponents{}, out, entity);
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

		std::string error;
		if (!FileSystem::WriteTextFile(filepath, out.c_str(), &error))
		{
			UG_CORE_ERROR("Failed to save scene '{0}': {1}", filepath.string(), error);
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

			const YAML::Node entities = data["Entities"];
			if (entities)
			{

				for (const auto& entityNode : entities)
				{
					uint64_t uuid = entityNode["Entity"].as<uint64_t>();
					currentEntityID = uuid;

					// The name first, so an error in a component can name the entity.
					TagComponent tag;
					if (const YAML::Node tagNode = entityNode[SavedFields<TagComponent>::Key])
					{
						FieldReader reader(tagNode, Entity());
						SavedFields<TagComponent>::Visit(reader, tag);
					}

					UG_CORE_TRACE("Deserialized entity with ID {0} and name {1}", uuid, tag.Tag);

					currentEntityName = tag.Tag;
					Entity deserializedEntity = m_scene->CreateEntityWithUUID(uuid, tag.Tag);

					ReadComponents(AllComponents{}, entityNode, deserializedEntity);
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
