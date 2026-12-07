/**
 * @file ScriptEngine.h
 * @brief The embedded Mono runtime, and the C# class, instance and field wrappers.
 * @ingroup group_scripting
 */

#pragma once

#include "Uge/Scene/Scene.h"
#include "Uge/Scene/Entity.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <type_traits>
#include <unordered_map>

extern "C"
{
	/** @brief A managed class. */
	typedef struct _MonoClass MonoClass;
	/** @brief A managed object. */
	typedef struct _MonoObject MonoObject;
	/** @brief A managed exception. */
	typedef struct _MonoException MonoException;
	/** @brief A managed method. */
	typedef struct _MonoMethod MonoMethod;
	/** @brief A loaded assembly. */
	typedef struct _MonoAssembly MonoAssembly;
	/** @brief An assembly's metadata image. */
	typedef struct _MonoImage MonoImage;
	/** @brief A field of a managed class. */
	typedef struct _MonoClassField MonoClassField;
}

namespace Uge
{

	/**
	 * @brief The C# field types the engine can show and save. Other fields are ignored.
	 * @ingroup group_scripting
	 */
	enum class ScriptFieldType
	{
		None = 0, ///< Unsupported.
		Float, ///< `float`
		Double, ///< `double`

		Vector2, ///< `Uge.Vector2`
		Vector3, ///< `Uge.Vector3`
		Vector4, ///< `Uge.Vector4`

		Int, ///< `int`
		UInt, ///< `uint`
		Long, ///< `long`
		ULong, ///< `ulong`
		Short, ///< `short`
		UShort, ///< `ushort`

		Bool, ///< `bool`

		Byte, ///< `sbyte`
		UByte, ///< `byte`
		Char, ///< `char`

		String, ///< `string`

		Entity ///< `Uge.Entity`, stored as a UUID.
	};

	/**
	 * @brief A public field of a C# class.
	 * @ingroup group_scripting
	 */
	struct ScriptField
	{
		std::string Name; ///< Name in C#.
		ScriptFieldType Type; ///< Type.
		MonoClassField* ClassField = nullptr; ///< Mono handle for reading and writing it.


	};


	/**
	 * @brief A script field and its value, kept outside the managed heap.
	 * @ingroup group_scripting
	 *
	 * The value survives without a managed object: before play starts and across an
	 * assembly reload.
	 *
	 * A `String` field's value is read and written with GetString() and SetString(). Every
	 * other type is held in a 16-byte buffer, read with GetValue() and written with
	 * SetValue() as this C++ type:
	 *
	 * | Field type | C++ type |
	 * | --- | --- |
	 * | `Float`, `Double` | `float`, `double` |
	 * | `Bool` | `bool` |
	 * | `Char` | `uint16_t`, a UTF-16 code unit like C#'s `char` |
	 * | `Byte`, `Short`, `Int`, `Long` | `int8_t`, `int16_t`, `int32_t`, `int64_t` |
	 * | `UByte`, `UShort`, `UInt`, `ULong` | `uint8_t`, `uint16_t`, `uint32_t`, `uint64_t` |
	 * | `Vector2`, `Vector3`, `Vector4` | `glm::vec2`, `glm::vec3`, `glm::vec4` |
	 * | `Entity` | Uge::UUID, 0 for none |
	 */
	struct ScriptFieldInstance
	{
		ScriptField Field; ///< The field.

		/** @brief Creates the instance with a zeroed value and an empty string. */
		ScriptFieldInstance()
		{
			memset(m_dataBuffer, 0, sizeof(m_dataBuffer));
		}

		/**
		 * @brief The stored value of a field that isn't a `String`.
		 * @tparam T The C++ type of the field's type. Not checked against it.
		 * @return The value.
		 */
		template<typename T>
		T GetValue() const
		{
			static_assert(sizeof(T) <= sizeof(m_dataBuffer), "Type too large!");
			static_assert(std::is_trivially_copyable_v<T>, "Only plain values fit in the buffer");
			T value;
			memcpy(&value, m_dataBuffer, sizeof(T));
			return value;
		}

		/**
		 * @brief Stores the value of a field that isn't a `String`.
		 * @tparam T The C++ type of the field's type.
		 * @param value The value.
		 */
		template<typename T>
		void SetValue(T value)
		{
			static_assert(sizeof(T) <= sizeof(m_dataBuffer), "Type too large!");
			static_assert(std::is_trivially_copyable_v<T>, "Only plain values fit in the buffer");
			memset(m_dataBuffer, 0, sizeof(m_dataBuffer));
			memcpy(m_dataBuffer, &value, sizeof(T));
		}

		/**
		 * @brief The stored value of a `String` field.
		 * @return UTF-8 text; empty for a null string.
		 */
		const std::string& GetString() const { return m_string; }

		/**
		 * @brief Stores the value of a `String` field.
		 * @param value UTF-8 text.
		 */
		void SetString(std::string value) { m_string = std::move(value); }

	private:
		char m_dataBuffer[16];
		std::string m_string;

		friend class ScriptInstance;

	};

	/**
	 * @brief One entity's stored field values, by field name.
	 * @ingroup group_scripting
	 */
	using ScriptFieldMap = std::unordered_map<std::string, ScriptFieldInstance>;


	/**
	 * @brief A C# class from a loaded assembly, with its public fields.
	 * @ingroup group_scripting
	 */
	class ScriptClass
	{
	public:
		/** @brief A wrapper bound to no class. */
		ScriptClass() = default;

		/**
		 * @brief Looks a class up.
		 * @param classNamespace C# namespace, such as `Sandbox`.
		 * @param className Class name.
		 * @param isCore `true` to look in `Uge-ScriptCore` instead of the project's assembly.
		 */
		ScriptClass(const std::string& classNamespace, const std::string& className, bool isCore = false);

		/**
		 * @brief Allocates an object of the class, without running its constructors.
		 * @return The object, or null if Mono can't create it.
		 */
		MonoObject* Instantiate();

		/**
		 * @brief A method, by name and parameter count.
		 * @param name Method name.
		 * @param parameterCount Number of parameters.
		 * @return The method, or null. Base classes aren't searched.
		 */
		MonoMethod* GetMethod(const std::string& name, int parameterCount);
		/**
		 * @brief Calls a method, and catches any exception it throws.
		 * @param instance Object to call on; null for a static method.
		 * @param method The method. If it is null, nothing is called.
		 * @param params Pointers to the arguments, or null.
		 * @param exception Set to the exception the method threw, or to null.
		 * @return The boxed result; null for `void`, a null method, or an exception.
		 *
		 * An exception that isn't caught would reach Mono's unhandled-exception handler, which
		 * ends the process.
		 */
		MonoObject* InvokeMethod(MonoObject* instance, MonoMethod* method, void** params, MonoObject** exception);

		/**
		 * @brief The class's full name.
		 * @return The name, such as `Sandbox.Player`.
		 */
		std::string GetFullName() const;

		/**
		 * @brief The public fields.
		 * @return Fields by name.
		 */
		const std::unordered_map<std::string, ScriptField>& GetFields() const { return m_fields; }

	private:
		std::string m_classNamspace;
		std::string m_className;

		std::unordered_map<std::string, ScriptField> m_fields;

		MonoClass* m_monoClass = nullptr;

		friend class ScriptEngine;

	};


	/**
	 * @brief A script object attached to one entity.
	 * @ingroup group_scripting
	 *
	 * Holds the managed object through a strong GC handle. Mono doesn't scan native memory,
	 * so a raw pointer would neither keep the object alive nor follow it when it moves.
	 *
	 * An exception thrown by the script is logged with its managed stack trace, and the
	 * editor keeps running.
	 */
	class ScriptInstance
	{

	public:
		/**
		 * @brief Creates the object, runs the class's parameterless constructor, then the
		 * `Entity` constructor with the entity's UUID.
		 * @param scriptClass Class to create.
		 * @param entity The entity.
		 *
		 * If the class has no parameterless constructor, or the object can't be created, or a
		 * constructor throws, it logs an error and IsConstructed() returns `false`.
		 */
		ScriptInstance(Ref<ScriptClass> scriptClass, Entity entity);

		/**
		 * @brief Releases the GC handle, so Mono can collect the object. Logs how often
		 * `OnUpdate` repeated its last exception, if that hasn't been logged.
		 */
		~ScriptInstance();

		/** @brief Not copyable; both copies would free the GC handle. */
		ScriptInstance(const ScriptInstance&) = delete;
		/** @brief Not copyable; both copies would free the GC handle. */
		ScriptInstance& operator=(const ScriptInstance&) = delete;

		/**
		 * @brief Whether the constructors ran without throwing.
		 * @return `false` if construction failed; the instance mustn't be used then.
		 */
		bool IsConstructed() const { return m_constructed; }

		/** @brief Calls the script's `OnCreate`, if it has one. Logs an exception. */
		void InvokeOnCreate();
		/**
		 * @brief Calls the script's `OnUpdate`, if it has one, through an unmanaged thunk.
		 * @param ts Seconds since the last frame.
		 *
		 * An exception is logged. If the next calls throw the same exception again, they are
		 * counted, and the count is logged once a call returns normally or throws something
		 * else, so a script that throws every frame doesn't fill the log.
		 */
		void InvokeOnUpdate(float ts);

		/**
		 * @brief The script's class.
		 * @return The class.
		 */
		Ref<ScriptClass> GetScriptClass() { return m_scriptClass; }

		/**
		 * @brief Reads a field of the object.
		 * @param name Field name.
		 * @param value Receives the field and its value. A null string reads as an empty one,
		 * and a null `Entity` as UUID 0.
		 * @return `false` if the class has no such field, or its type is `None`.
		 */
		bool GetFieldValue(const std::string& name, ScriptFieldInstance& value);

		/**
		 * @brief Writes a field of the object.
		 * @param name Field name.
		 * @param value The value. Its `Field.Type` must be the field's type.
		 * @return `false`, writing nothing, if the class has no such field, its type is
		 * `None`, or the value has another type.
		 *
		 * A `String` gets a new managed string. An `Entity` gets a new `Uge.Entity` object
		 * with the UUID, or null for 0.
		 */
		bool SetFieldValue(const std::string& name, const ScriptFieldInstance& value);

		/**
		 * @brief The managed object.
		 * @return The object. Don't keep the pointer: the collector can move the object.
		 */
		MonoObject* GetManagedMonoObject();

	private:
		void LogException(const std::string& source, const std::string& text) const;
		void LogRepeatedUpdateExceptions();

	private:
		// The thunk for `void OnUpdate(float)`: the object, the argument, then where the thunk
		// stores an exception.
		using OnUpdateThunk = void(*)(MonoObject*, float, MonoException**);

		Ref<ScriptClass> m_scriptClass;
		uint32_t m_gcHandle = 0;				///< Strong GC handle that keeps the object alive.
		MonoMethod* m_onCreateMethod = nullptr;
		OnUpdateThunk m_onUpdateThunk = nullptr;
		bool m_constructed = false;

		// For messages. Copied at creation, so the destructor doesn't read the entity.
		std::string m_entityName;
		UUID m_entityID;

		// The text of the last exception OnUpdate threw, and how many calls since have thrown
		// it again without being logged.
		std::string m_lastUpdateException;
		uint32_t m_repeatedUpdateExceptions = 0;

		friend class ScriptEngine;

	};

	/**
	 * @brief Runs the Mono runtime and the entity scripts.
	 * @ingroup group_scripting
	 *
	 * Loads `Uge-ScriptCore` and the project's script assembly,
	 * Uge::ProjectConfig::ScriptModulePath.
	 */
	class ScriptEngine
	{

	public:
		/**
		 * @brief Starts Mono and registers the internal calls. Call once per process.
		 *
		 * Without the Mono runtime or the core assembly in the working directory, scripting
		 * is disabled, but field values can still be stored.
		 */
		static void Init();
		/** @brief Unloads the project's scripts and shuts Mono down. */
		static void Shutdown();

		/**
		 * @brief Loads the core assembly and the active project's script assembly, finds the
		 * entity classes, and watches the script assembly for rebuilds.
		 *
		 * Does nothing when scripting is disabled. Call UnloadProject() first if another
		 * project's scripts are loaded.
		 *
		 * The script assembly is watched even if it fails to load, as long as its folder
		 * exists. When the file is written, deleted or renamed, both assemblies are reloaded
		 * through ReloadAssembly(), on the main thread, once the file exists and has gone half
		 * a second without changing.
		 */
		static void LoadProject();
		/**
		 * @brief Stops watching the script assembly, destroys the script objects, forgets the
		 * classes and stored field values, and unloads the app domain. Safe when nothing is
		 * loaded.
		 */
		static void UnloadProject();

		/**
		 * @brief Loads `Uge-ScriptCore`.
		 * @param filePath The DLL.
		 * @return `true` on success.
		 */
		static bool LoadAssembly(const std::filesystem::path& filePath);

		/**
		 * @brief Loads the project's script assembly into the app domain LoadAssembly() created.
		 * @param filePath The DLL. Kept for ReloadAssembly(), even if loading fails.
		 * @return `true` on success.
		 */
		static bool LoadAppAssembly(const std::filesystem::path& filePath);

		/**
		 * @brief Reloads both assemblies, to pick up rebuilt scripts. Call on the main thread.
		 *
		 * During Play it only logs, and OnRuntimeStop() queues the reload: unloading the app
		 * domain would destroy the running script objects. If either assembly fails to load,
		 * it logs an error and leaves no entity classes; the next rebuild of the scripts tries
		 * again. Stored field values survive; script objects don't.
		 */
		static void ReloadAssembly();

		/**
		 * @brief An entity class.
		 * @param name Full class name, such as `Sandbox.Player`.
		 * @return The class, or null.
		 */
		static Ref<ScriptClass> GetEntityClass(const std::string& name);

		/**
		 * @brief Every class deriving from `Entity`.
		 * @return Classes by full name.
		 */
		static std::unordered_map<std::string, Ref<ScriptClass>> GetEntityClasses();

		/**
		 * @brief An entity's stored field values.
		 * @param entityID The entity.
		 * @return The values, created empty if needed; null before Init() and after Shutdown().
		 *
		 * Values are kept even while their class isn't loaded.
		 */
		static ScriptFieldMap* GetScriptFieldMap(UUID entityID);

		/**
		 * @brief Forgets an entity's stored field values. Does nothing before Init() and after
		 * Shutdown().
		 * @param entityID The entity.
		 */
		static void RemoveScriptFieldMap(UUID entityID);

		/**
		 * @brief Starts scripting for a scene entering play mode.
		 * @param scene The scene; not owned.
		 */
		static void OnRuntimeStart(Scene* scene);
		/**
		 * @brief Destroys every script object and forgets the scene. If ReloadAssembly() was
		 * called during Play, queues the reload on the main thread.
		 */
		static void OnRuntimeStop();

		/**
		 * @brief Creates an entity's script object and calls `OnCreate`.
		 * @param entity An entity with a Uge::ScriptComponent.
		 *
		 * A missing class gets one warning and no object. An object whose construction fails is
		 * dropped too, after Uge::ScriptInstance::ScriptInstance has logged the error. A stored
		 * value whose type no longer matches its field is skipped, with a warning.
		 */
		static void OnCreateEntity(Entity entity);

		/**
		 * @brief Destroys an entity's script object, if it has one.
		 * @param entityID The entity.
		 *
		 * Its stored field values stay: the editor scene's entity has the same UUID.
		 */
		static void OnDestroyEntity(UUID entityID);

		/**
		 * @brief Calls an entity script's `OnUpdate`. Does nothing without a script object.
		 * @param entity The entity.
		 * @param ts Frame time.
		 */
		static void OnUpdateEntity(Entity entity, Timestep ts);

		/**
		 * @brief The scene running scripts.
		 * @return The scene, or null outside play mode.
		 */
		static Scene* GetSceneContext();
		/**
		 * @brief An entity's script object.
		 * @param entityID The entity.
		 * @return The instance, or null.
		 */
		static Ref<ScriptInstance> GetEntityScriptInstance(UUID entityID);

		/**
		 * @brief The core assembly's image.
		 * @return The image.
		 */
		static MonoImage* GetCoreAssemblyImage();

		/**
		 * @brief The managed object of an entity's script.
		 * @param entityID The entity.
		 * @return The object, or null if the entity has no script object.
		 */
		static MonoObject* GetManagedInstance(UUID entityID);

		/**
		 * @brief Whether a class is in the loaded assembly.
		 * @param fullClassName Full class name.
		 * @return `true` if it is.
		 */
		static bool EntityClassExists(const std::string& fullClassName);

	private:
		static void InitMono();
		static void ShutdownMono();

		static MonoObject* InstantiateClass(MonoClass* monoClass);
		static void LoadAssemblyClasses();

		friend class ScriptClass;

	};

	/**
	 * @brief Script field type conversions.
	 * @ingroup group_scripting
	 */
	namespace Utils
	{

		/**
		 * @brief The field type for a managed type name.
		 * @param typeName A name from `mono_type_get_name`, such as `System.Int32`.
		 * @return The type, or `None` with a warning for an unsupported one.
		 *
		 * The names are .NET's: `int` is `System.Int32` and `float` is `System.Single`.
		 */
		ScriptFieldType ScriptFieldTypeFromManagedName(const std::string& typeName);

		/**
		 * @brief Parses a name written by Uge::Utils::ScriptFieldTypeToString.
		 * @param fieldType The name.
		 * @return The type, or `None` for an unknown name.
		 */
		inline ScriptFieldType ScriptFieldTypeFromString(std::string_view fieldType)
		{
			if (fieldType == "None")    return ScriptFieldType::None;
			if (fieldType == "Float")   return ScriptFieldType::Float;
			if (fieldType == "Double")  return ScriptFieldType::Double;
			if (fieldType == "Bool")    return ScriptFieldType::Bool;
			if (fieldType == "Char")    return ScriptFieldType::Char;
			if (fieldType == "String")  return ScriptFieldType::String;
			if (fieldType == "Byte")    return ScriptFieldType::Byte;
			if (fieldType == "Short")   return ScriptFieldType::Short;
			if (fieldType == "Int")     return ScriptFieldType::Int;
			if (fieldType == "Long")    return ScriptFieldType::Long;
			if (fieldType == "UByte")   return ScriptFieldType::UByte;
			if (fieldType == "UShort")  return ScriptFieldType::UShort;
			if (fieldType == "UInt")    return ScriptFieldType::UInt;
			if (fieldType == "ULong")   return ScriptFieldType::ULong;
			if (fieldType == "Vector2") return ScriptFieldType::Vector2;
			if (fieldType == "Vector3") return ScriptFieldType::Vector3;
			if (fieldType == "Vector4") return ScriptFieldType::Vector4;
			if (fieldType == "Entity")  return ScriptFieldType::Entity;

			return ScriptFieldType::None;
		}

		/**
		 * @brief The serialized name of a field type.
		 * @param fieldtype The type.
		 * @return A name such as `"Vector3"`, or `"<invalid>"`.
		 */
		inline const char* ScriptFieldTypeToString(ScriptFieldType fieldtype)
		{

			switch (fieldtype)
			{
				case Uge::ScriptFieldType::Float:
				{
					return "Float";
				}
				case Uge::ScriptFieldType::Double:
				{
					return "Double";
				}
				case Uge::ScriptFieldType::Vector2:
				{
					return "Vector2";
				}
				case Uge::ScriptFieldType::Vector3:
				{
					return "Vector3";
				}
				case Uge::ScriptFieldType::Vector4:
				{
					return "Vector4";
				}
				case Uge::ScriptFieldType::Long:
				{
					return "Long";
				}
				case Uge::ScriptFieldType::ULong:
				{
					return "ULong";
				}
				case Uge::ScriptFieldType::Int:
				{
					return "Int";
				}
				case Uge::ScriptFieldType::UInt:
				{
					return "UInt";
				}
				case Uge::ScriptFieldType::Bool:
				{
					return "Bool";
				}
				case Uge::ScriptFieldType::Short:
				{
					return "Short";
				}
				case Uge::ScriptFieldType::UShort:
				{
					return "UShort";
				}
				case Uge::ScriptFieldType::Byte:
				{
					return "Byte";
				}
				case Uge::ScriptFieldType::UByte:
				{
					return "UByte";
				}
				case Uge::ScriptFieldType::Char:
				{
					return "Char";
				}
				case Uge::ScriptFieldType::String:
				{
					return "String";
				}
				case Uge::ScriptFieldType::Entity:
				{
					return "Entity";
				}
			
			}

			return "<invalid>";
		}

	}

}
