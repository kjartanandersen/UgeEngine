#include <ugpch.h>
#include "ScriptEngine.h"

#include <mono/jit/jit.h>
#include <mono/metadata/assembly.h>
#include <mono/metadata/object.h>
#include <mono/metadata/attrdefs.h>
#include <mono/metadata/mono-gc.h>

#include <glm/glm.hpp>
#include <FileWatch.hpp>

#include <atomic>
#include <chrono>

#include "ScriptGlue.h"
#include "Uge/Core/Application.h"
#include "Uge/Core/Timer.h"
#include "Uge/Core/Buffer.h"
#include "Uge/Core/FileSystem.h"
#include "Uge/Project/Project.h"

namespace Uge
{

	// Relative to the working directory, like every engine resource; for the editor that is
	// UgeEditor/.
	static constexpr const char* s_monoAssembliesPath = "mono/lib";
	static constexpr const char* s_coreAssemblyPath = "Resources/Scripts/Uge-ScriptCore.dll";

	// A rebuilt script assembly is reloaded once it has gone this long without changing, so
	// the build writing it has finished.
	static constexpr std::chrono::milliseconds s_reloadQuietTime{ 500 };

	static std::unordered_map<std::string, ScriptFieldType> s_scriptFieldTypeMap =
	{
		{ "System.Single", ScriptFieldType::Float },
		{ "System.Double", ScriptFieldType::Double },

		{ "Uge.Vector2", ScriptFieldType::Vector2 },
		{ "Uge.Vector3", ScriptFieldType::Vector3 },
		{ "Uge.Vector4", ScriptFieldType::Vector4 },

		{ "System.Int32", ScriptFieldType::Int },
		{ "System.UInt32", ScriptFieldType::UInt },
		{ "System.Int64", ScriptFieldType::Long },
		{ "System.UInt64", ScriptFieldType::ULong },
		{ "System.Int16", ScriptFieldType::Short },
		{ "System.UInt16", ScriptFieldType::UShort },

		{ "System.Boolean", ScriptFieldType::Bool },
		{ "System.SByte", ScriptFieldType::Byte },
		{ "System.Byte", ScriptFieldType::UByte },
		{ "System.Char", ScriptFieldType::Char },

		{ "System.String", ScriptFieldType::String },

		{ "Uge.Entity", ScriptFieldType::Entity }
	};

	namespace Utils
	{
		/**
		 * @brief Logs every type in an assembly.
		 * @param assembly The assembly.
		 */
		void PrintAssemblyTypes(MonoAssembly* assembly)
		{

			MonoImage* image = mono_assembly_get_image(assembly);
			const MonoTableInfo* typeDefinitionsTable = mono_image_get_table_info(image, MONO_TABLE_TYPEDEF);
			int32_t numTypes = mono_table_info_get_rows(typeDefinitionsTable);

			for (int32_t i = 0; i < numTypes; i++)
			{

				uint32_t cols[MONO_TYPEDEF_SIZE];
				mono_metadata_decode_row(typeDefinitionsTable, i, cols, MONO_TYPEDEF_SIZE);

				const char* nameSpace = mono_metadata_string_heap(image, cols[MONO_TYPEDEF_NAMESPACE]);
				const char* name = mono_metadata_string_heap(image, cols[MONO_TYPEDEF_NAME]);

				UG_CORE_TRACE("{0}.{1}", nameSpace, name);

			}

		}


		static MonoAssembly* LoadMonoAssembly(const std::filesystem::path& assemblyPath)
		{

			ScopedBuffer fileData = FileSystem::ReadFileBinary(assemblyPath);

			MonoImageOpenStatus status;
			MonoImage* image = mono_image_open_from_data_full(fileData.As<char>(), (uint32_t)fileData.Size(), 1, &status, 0);


			if (status != MONO_IMAGE_OK)
			{
				const char* errorMsg = mono_image_strerror(status);
				UG_CORE_ERROR("Error: {0}", errorMsg);

				return nullptr;
			}

			std::string assemblyPathStr = assemblyPath.string();
			MonoAssembly* assembly = mono_assembly_load_from_full(image, assemblyPathStr.c_str(), &status, 0);
			mono_image_close(image);

			return assembly;

		}

		ScriptFieldType ScriptFieldTypeFromManagedName(const std::string& typeName)
		{
			auto it = s_scriptFieldTypeMap.find(typeName);
			if (it == s_scriptFieldTypeMap.end())
			{
				UG_CORE_WARN("Script fields of type {0} aren't supported: scripts can use them, but the editor can't set or save their values", typeName);
				return ScriptFieldType::None;
			}
			return it->second;
		}

		/**
		 * @brief The field type of a managed type.
		 * @param monoType The managed type.
		 * @return The type, or `None` if unsupported.
		 */
		ScriptFieldType MonoTypeToScriptFieldType(MonoType* monoType)
		{
			// mono_type_get_name allocates the string; the caller frees it.
			char* typeName = mono_type_get_name(monoType);
			ScriptFieldType type = ScriptFieldTypeFromManagedName(typeName);
			mono_free(typeName);
			return type;
		}

	}

	/**
	 * @brief The script engine's Mono state.
	 */
	struct ScriptEngineData
	{

		MonoDomain* RootDomain = nullptr; ///< Created once at startup.
		MonoDomain* AppDomain = nullptr; ///< Holds the assemblies; recreated on reload.

		MonoAssembly* CoreAssembly = nullptr; ///< `Uge-ScriptCore`.
		MonoImage* CoreAssemblyImage = nullptr; ///< #CoreAssembly's image.

		MonoAssembly* AppAssembly = nullptr; ///< The project's script assembly.
		MonoImage* AppAssemblyImage = nullptr; ///< #AppAssembly's image.

		std::filesystem::path CoreAssemblyFilePath; ///< Where #CoreAssembly was loaded from.
		std::filesystem::path AppAssemblyFilePath; ///< Where #AppAssembly was loaded from; watched for changes.

		ScriptClass EntityMonoClass; ///< The `Entity` base class.

		std::unordered_map<std::string, Ref<ScriptClass>> EntityClasses; ///< Script classes, by full name.
		std::unordered_map<UUID, Ref<ScriptInstance>> EntityInstances; ///< Script objects, by entity UUID.
		std::unordered_map<UUID, ScriptFieldMap> EntityScriptFields; ///< Stored field values; kept across reloads.

		Scope<filewatch::FileWatch<std::string>> AppAssemblyFileWatcher = nullptr; ///< Reports changes to the script assembly, on its own threads.

		/// Set on the watcher's thread when the script assembly changes, which queues a reload
		/// on the main thread; cleared when the reload starts.
		std::atomic<bool> AppAssemblyReloadPending{ false };
		/// When the watcher last saw the script assembly change, in `steady_clock` ticks.
		std::atomic<std::chrono::steady_clock::rep> AppAssemblyLastChange{ 0 };
		/// A reload was asked for during Play; OnRuntimeStop() queues it.
		bool ReloadAfterRuntimeStop = false;

		Scene* SceneContext = nullptr; ///< Scene running scripts; null outside play mode.
	};

	static ScriptEngineData* s_data = nullptr;

	/** @brief Now, in the ticks `ScriptEngineData::AppAssemblyLastChange` holds. */
	static std::chrono::steady_clock::rep SteadyClockTicks()
	{
		return std::chrono::steady_clock::now().time_since_epoch().count();
	}

	/**
	 * @brief Reloads the script assembly once it has gone `s_reloadQuietTime` without
	 * changing; until then, queues itself again for the next frame. Runs on the main thread.
	 */
	static void ReloadAppAssemblyWhenUnchanged()
	{
		// UnloadProject, or a reload from the menu, has already dealt with the change.
		if (!s_data || !s_data->AppAssemblyReloadPending)
		{
			return;
		}

		const std::chrono::steady_clock::duration sinceChange(SteadyClockTicks() - s_data->AppAssemblyLastChange);
		if (sinceChange < s_reloadQuietTime)
		{
			Application::Get().SubmitToMainThreadQueue(ReloadAppAssemblyWhenUnchanged);
			return;
		}

		// Cleared before the file is looked at, so a change from here on queues a new check.
		s_data->AppAssemblyReloadPending = false;

		// A rebuild deletes the file before it compiles; writing it again queues a new check.
		std::error_code error;
		if (!std::filesystem::exists(s_data->AppAssemblyFilePath, error))
		{
			return;
		}

		ScriptEngine::ReloadAssembly();
	}

	/**
	 * @brief Called on the watcher's thread when the script assembly is written, deleted or
	 * renamed. Records the time, and queues ReloadAppAssemblyWhenUnchanged() on the main
	 * thread unless it is queued already.
	 */
	static void OnAppAssemblyChanged()
	{
		// Stored before the flag, so the queued check sees this change's time.
		s_data->AppAssemblyLastChange = SteadyClockTicks();
		if (!s_data->AppAssemblyReloadPending.exchange(true))
		{
			Application::Get().SubmitToMainThreadQueue(ReloadAppAssemblyWhenUnchanged);
		}
	}

	/**
	 * @brief Starts watching the script assembly for rebuilds. Logs a warning if its folder
	 * doesn't exist.
	 *
	 * The folder is watched, so the watch lasts while a rebuild deletes the file and writes
	 * it again.
	 */
	static void WatchAppAssembly()
	{
		const std::string directory = s_data->AppAssemblyFilePath.parent_path().string();
		const std::string fileName = s_data->AppAssemblyFilePath.filename().string();
		try
		{
			s_data->AppAssemblyFileWatcher = CreateScope<filewatch::FileWatch<std::string>>(directory,
				[fileName](const std::string& changedPath, const filewatch::Event)
				{
					// Relative to the watched folder.
					if (changedPath == fileName)
					{
						OnAppAssemblyChanged();
					}
				});
		}
		catch (const std::system_error& e)
		{
			UG_CORE_WARN("Can't watch {0} for rebuilds of {1} ({2}); after building the scripts, reload them by hand (Ctrl+R in the editor).",
				directory, fileName, e.what());
		}
	}

	ScriptClass::ScriptClass(const std::string& classNamespace, const std::string& className, bool isCore)
		: m_classNamspace(classNamespace), m_className(className)
	{

		m_monoClass = mono_class_from_name(isCore ? s_data->CoreAssemblyImage : s_data->AppAssemblyImage, 
			classNamespace.c_str(), className.c_str());

	}

	MonoObject* ScriptClass::Instantiate()
	{
		return ScriptEngine::InstantiateClass(m_monoClass);
	}

	MonoMethod* ScriptClass::GetMethod(const std::string& name, int parameterCount)
	{

		return mono_class_get_method_from_name(m_monoClass, name.c_str(), parameterCount);


	}

	MonoObject* ScriptClass::InvokeMethod(MonoObject* instance, MonoMethod* method, void** params, MonoObject** exception)
	{
		*exception = nullptr;
		if (!method)
		{
			return nullptr;
		}

		return mono_runtime_invoke(method, instance, params, exception);
	}

	std::string ScriptClass::GetFullName() const
	{
		return m_classNamspace.empty() ? m_className : m_classNamspace + "." + m_className;
	}

	/**
	 * @brief The exception's `ToString()`: its type, message and managed stack trace.
	 * @param exception The exception.
	 * @return The text, or the exception's type name if `ToString()` throws as well.
	 */
	static std::string ManagedExceptionText(MonoObject* exception)
	{
		MonoObject* toStringException = nullptr;
		MonoString* managedText = mono_object_to_string(exception, &toStringException);
		if (!managedText || toStringException)
		{
			MonoClass* exceptionClass = mono_object_get_class(exception);
			return fmt::format("{}.{} (its ToString() threw as well)",
				mono_class_get_namespace(exceptionClass), mono_class_get_name(exceptionClass));
		}

		char* utf8 = mono_string_to_utf8(managedText);
		std::string text = utf8 ? utf8 : "";
		mono_free(utf8);

		// Mono ends the stack trace with a space and a line break.
		text.erase(text.find_last_not_of(" \t\r\n") + 1);
		return text;
	}


	void ScriptEngine::Init()
	{
		s_data = new ScriptEngineData();

		// mono_jit_init ends the process without a log line if it can't find mscorlib, so
		// check first and run without scripts.
		if (!std::filesystem::exists(s_monoAssembliesPath) || !std::filesystem::exists(s_coreAssemblyPath))
		{
			UG_CORE_ERROR("Scripting disabled: '{0}' or '{1}' not found in the working directory '{2}'. Run the editor from UgeEditor/.",
				s_monoAssembliesPath, s_coreAssemblyPath, std::filesystem::current_path().string());
			return;
		}

		InitMono();
		ScriptGlue::RegisterFunctions();
	}

	void ScriptEngine::LoadProject()
	{
		// No root domain means Init() disabled scripting.
		if (!s_data || !s_data->RootDomain)
		{
			return;
		}

		if (!LoadAssembly(s_coreAssemblyPath))
		{
			UG_CORE_ERROR("ScriptEngine Could not load Uge-ScriptCore assembly!");
			return;
		}

		const std::filesystem::path scriptModulePath =
			Project::GetAssetDirectory() / Project::GetActive()->GetConfig().ScriptModulePath;
		const bool appLoaded = LoadAppAssembly(scriptModulePath);

		// Watched even if it didn't load, so that rebuilding the scripts loads them.
		WatchAppAssembly();

		if (!appLoaded)
		{
			UG_CORE_ERROR("ScriptEngine Could not load app assembly!");
			return;
		}

		LoadAssemblyClasses();
		ScriptGlue::RegisterComponents();
		s_data->EntityMonoClass = ScriptClass("Uge", "Entity", true);
	}

	void ScriptEngine::UnloadProject()
	{
		if (!s_data)
		{
			return;
		}

		// Destroying the watcher joins its threads, so no new reload gets queued. A reload
		// already in the main-thread queue sees the cleared flag and does nothing.
		s_data->AppAssemblyFileWatcher.reset();
		s_data->AppAssemblyReloadPending = false;
		s_data->ReloadAfterRuntimeStop = false;

		// GC handles belong to the app domain, so the instances go before it does.
		s_data->EntityInstances.clear();
		s_data->EntityClasses.clear();
		s_data->EntityScriptFields.clear();
		s_data->EntityMonoClass = ScriptClass();
		s_data->SceneContext = nullptr;

		if (s_data->AppDomain)
		{
			mono_domain_set(mono_get_root_domain(), false);
			mono_domain_unload(s_data->AppDomain);
			s_data->AppDomain = nullptr;
		}

		s_data->CoreAssembly = nullptr;
		s_data->CoreAssemblyImage = nullptr;
		s_data->AppAssembly = nullptr;
		s_data->AppAssemblyImage = nullptr;
	}

	void ScriptEngine::Shutdown()
	{
		if (!s_data)
		{
			return;
		}

		UnloadProject();

		ShutdownMono();
		delete s_data;
		s_data = nullptr;
	}



	/**
	 * @brief Makes Mono's JIT test for null before each dereference in managed code. Call
	 * before `mono_jit_init`, which reads `MONO_DEBUG`. Options already in `MONO_DEBUG` are
	 * kept.
	 *
	 * Without it, a null dereference in a script faults, and Mono turns the access violation
	 * into a NullReferenceException. A debugger attached to the editor stops on each of those
	 * access violations, every frame, although Mono handles them.
	 */
	static void EnableExplicitNullChecks()
	{
		constexpr const char* option = "explicit-null-checks";

		std::string options;
		char* existing = nullptr;
		size_t length = 0;
		if (_dupenv_s(&existing, &length, "MONO_DEBUG") == 0 && existing)
		{
			options = existing;
			free(existing);
		}

		if (options.find(option) != std::string::npos)
		{
			return;
		}

		options += options.empty() ? option : std::string(",") + option;
		_putenv_s("MONO_DEBUG", options.c_str());
	}

	void ScriptEngine::InitMono()
	{
		mono_set_assemblies_path(s_monoAssembliesPath);
		EnableExplicitNullChecks();

		MonoDomain* rootDomain = mono_jit_init("UgeJITRuntime");
		UG_CORE_ASSERT(rootDomain);


		s_data->RootDomain = rootDomain;
	}

	void ScriptEngine::ShutdownMono()
	{
		// Null when Init didn't start Mono, for lack of the runtime files.
		if (!s_data->RootDomain)
		{
			return;
		}

		mono_domain_set(mono_get_root_domain(), false);

		if (s_data->AppDomain)
		{
			mono_domain_unload(s_data->AppDomain);
			s_data->AppDomain = nullptr;
		}

		mono_jit_cleanup(s_data->RootDomain);
		s_data->RootDomain = nullptr;
	}

	bool ScriptEngine::LoadAssembly(const std::filesystem::path& filePath)
	{

		// Mono takes the name as a char*.
		char domainName[] = "UgeScriptRuntime";
		s_data->AppDomain = mono_domain_create_appdomain(domainName, nullptr);
		mono_domain_set(s_data->AppDomain, true);

		s_data->CoreAssemblyFilePath = filePath;
		s_data->CoreAssembly = Utils::LoadMonoAssembly(filePath);

		if (s_data->CoreAssembly == nullptr)
		{
			return false;
		}

		s_data->CoreAssemblyImage = mono_assembly_get_image(s_data->CoreAssembly);

		// Utils::PrintAssemblyTypes(s_data->CoreAssembly);

		return true;


	}

	bool ScriptEngine::LoadAppAssembly(const std::filesystem::path& filePath)
	{

		s_data->AppAssemblyFilePath = filePath;
		s_data->AppAssembly = Utils::LoadMonoAssembly(filePath);

		if (s_data->AppAssembly == nullptr)
		{
			return false;
		}

		s_data->AppAssemblyImage = mono_assembly_get_image(s_data->AppAssembly);

		// Utils::PrintAssemblyTypes(s_data->CoreAssembly);

		UG_CORE_INFO("Loaded App Assembly At: {0}", filePath.string());
		return true;
		
	}

	void ScriptEngine::ReloadAssembly()
	{
		if (!s_data || !s_data->RootDomain || !s_data->AppDomain)
		{
			UG_CORE_WARN("Scripting isn't running; nothing to reload.");
			return;
		}

		// Unloading the domain now would take the running scripts' objects with it.
		if (s_data->SceneContext)
		{
			if (!s_data->ReloadAfterRuntimeStop)
			{
				UG_CORE_INFO("The script assembly will be reloaded when Play stops.");
				s_data->ReloadAfterRuntimeStop = true;
			}
			return;
		}

		Timer timer;

		// The watcher also reports last-access changes, so it is stopped while the assemblies
		// are read, and started again after. Stopping it joins its threads, so the flag can't
		// be set again between these two lines.
		s_data->AppAssemblyFileWatcher.reset();
		s_data->AppAssemblyReloadPending = false;
		s_data->ReloadAfterRuntimeStop = false;

		// GC handles belong to the domain being unloaded, so the instances go first. Outside
		// Play there are none.
		s_data->EntityInstances.clear();
		s_data->EntityClasses.clear();
		s_data->EntityMonoClass = ScriptClass();

		mono_domain_set(mono_get_root_domain(), false);
		mono_domain_unload(s_data->AppDomain);
		s_data->AppDomain = nullptr;
		s_data->CoreAssembly = nullptr;
		s_data->CoreAssemblyImage = nullptr;
		s_data->AppAssembly = nullptr;
		s_data->AppAssemblyImage = nullptr;

		// LoadAssembly creates the new app domain, which needs the core assembly as well.
		const bool loaded = LoadAssembly(s_data->CoreAssemblyFilePath)
			&& LoadAppAssembly(s_data->AppAssemblyFilePath);

		if (loaded)
		{
			LoadAssemblyClasses();
			s_data->EntityMonoClass = ScriptClass("Uge", "Entity", true);
			ScriptGlue::RegisterComponents();

			UG_CORE_INFO("Reloaded the script assemblies in {0:.1f} ms", timer.ElapsedMillis());
		}
		else
		{
			UG_CORE_ERROR("Could not reload the script assemblies ({0} and {1}). Scripts won't run until a reload succeeds; rebuilding them tries again.",
				s_data->CoreAssemblyFilePath.string(), s_data->AppAssemblyFilePath.string());
		}

		WatchAppAssembly();
	}

	Ref<ScriptClass> ScriptEngine::GetEntityClass(const std::string& name)
	{
		// Null before Init() and after Shutdown().
		if (!s_data)
		{
			UG_CORE_WARN("Script engine data is null");
			return nullptr;
		}

		auto it = s_data->EntityClasses.find(name);
		if (it == s_data->EntityClasses.end())
		{
			UG_CORE_WARN("Entity class not found: {0}", name);
			return nullptr;
		}

		return it->second;
	}

	std::unordered_map<std::string, Ref<ScriptClass>> ScriptEngine::GetEntityClasses()
	{
		return s_data->EntityClasses;
	}

	ScriptFieldMap* ScriptEngine::GetScriptFieldMap(UUID entityID)
	{
		// Null before Init() and after Shutdown().
		if (!s_data)
		{
			return nullptr;
		}

		return &s_data->EntityScriptFields[entityID];
	}

	void ScriptEngine::RemoveScriptFieldMap(UUID entityID)
	{
		if (!s_data)
		{
			return;
		}

		s_data->EntityScriptFields.erase(entityID);
	}

	bool ScriptEngine::EntityClassExists(const std::string& fullClassName)
	{

		return s_data->EntityClasses.find(fullClassName) != s_data->EntityClasses.end();
	}

	MonoObject* ScriptEngine::InstantiateClass(MonoClass* monoClass)
	{
		// Runs no constructor: ScriptInstance runs them through InvokeMethod, which catches
		// their exceptions. mono_runtime_object_init would end the process on one.
		return mono_object_new(s_data->AppDomain, monoClass);
	}

	void ScriptEngine::LoadAssemblyClasses()
	{

		s_data->EntityClasses.clear();

		const MonoTableInfo* typeDefinitionsTable = mono_image_get_table_info(s_data->AppAssemblyImage, MONO_TABLE_TYPEDEF);
		int32_t numTypes = mono_table_info_get_rows(typeDefinitionsTable);
		MonoClass* entityClass = mono_class_from_name(s_data->CoreAssemblyImage, "Uge", "Entity");

		for (int32_t i = 0; i < numTypes; i++)
		{
			uint32_t cols[MONO_TYPEDEF_SIZE];
			mono_metadata_decode_row(typeDefinitionsTable, i, cols, MONO_TYPEDEF_SIZE);

			const char* nameSpace = mono_metadata_string_heap(s_data->AppAssemblyImage, cols[MONO_TYPEDEF_NAMESPACE]);
			const char* className = mono_metadata_string_heap(s_data->AppAssemblyImage, cols[MONO_TYPEDEF_NAME]);
			std::string fullName;
			if (strlen(nameSpace) != 0)
			{

				fullName = fmt::format("{}.{}", nameSpace, className);
			}
			else
			{

				fullName = className;
			}
			UG_CORE_TRACE("{0}", fullName.c_str());

			MonoClass* monoClass = mono_class_from_name(s_data->AppAssemblyImage, nameSpace, className);

			if (monoClass == entityClass)
			{

				continue;
			}

			bool isEntity = mono_class_is_subclass_of(monoClass, entityClass, false);
			if (!isEntity)
			{
				continue;
			}

			Ref<ScriptClass> scriptClass = CreateRef<ScriptClass>(nameSpace, className);

			s_data->EntityClasses[fullName] = scriptClass;
			
			int fieldCount = mono_class_num_fields(monoClass);

			UG_CORE_TRACE("{0} has {1} Fields: ", className, fieldCount);
			void* it = nullptr;
			MonoClassField* field;
			while ((field = mono_class_get_fields(monoClass, &it)) != nullptr)
			{
				const char* fieldName = mono_field_get_name(field);
				uint32_t flags = mono_field_get_flags(field);
				UG_CORE_TRACE("  {0} flags = {1}", fieldName, flags);
				if (flags & MONO_FIELD_ATTR_PUBLIC)
				{
					MonoType* type = mono_field_get_type(field);
					ScriptFieldType fieldType = Utils::MonoTypeToScriptFieldType(type);

					UG_CORE_TRACE("   {0} ({1}) is public", fieldName, Utils::ScriptFieldTypeToString(fieldType));

					scriptClass->m_fields[fieldName] = { fieldName, fieldType, field };

				}
			}
		}
	}

	ScriptInstance::ScriptInstance(Ref<ScriptClass> scriptClass, Entity entity)
		: m_scriptClass(scriptClass), m_entityName(entity.GetName()), m_entityID(entity.GetUUID())
	{
		const std::string className = m_scriptClass->GetFullName();

		// The script class's own constructor, which runs its field initializers. GetMethod
		// doesn't search base classes, so Entity's is never used in its place.
		MonoMethod* defaultConstructor = m_scriptClass->GetMethod(".ctor", 0);
		if (!defaultConstructor)
		{
			UG_CORE_ERROR("{0} has no parameterless constructor, so it can't be created for entity '{1}' ({2}); the script won't run.",
				className, m_entityName, (uint64_t)m_entityID);
			return;
		}

		MonoMethod* entityConstructor = s_data->EntityMonoClass.GetMethod(".ctor", 1);
		if (!entityConstructor)
		{
			UG_CORE_ERROR("Uge.Entity has no constructor that takes an entity ID, so Uge-ScriptCore.dll doesn't match the engine; {0} won't run on entity '{1}' ({2}).",
				className, m_entityName, (uint64_t)m_entityID);
			return;
		}

		MonoObject* object = m_scriptClass->Instantiate();
		if (!object)
		{
			UG_CORE_ERROR("Could not create a {0} object for entity '{1}' ({2}); the script won't run.",
				className, m_entityName, (uint64_t)m_entityID);
			return;
		}

		// Held by a GC handle at once, or the next collection could free or move the object.
		m_gcHandle = mono_gchandle_new(object, false);

		// The Entity constructor then sets the entity's UUID. A static constructor that throws
		// shows up here too, as a TypeInitializationException from the first call.
		MonoObject* exception = nullptr;
		m_scriptClass->InvokeMethod(GetManagedMonoObject(), defaultConstructor, nullptr, &exception);
		if (!exception)
		{
			UUID entityID = m_entityID;
			void* param = &entityID;
			m_scriptClass->InvokeMethod(GetManagedMonoObject(), entityConstructor, &param, &exception);
		}
		if (exception)
		{
			LogException("The " + className + " constructor", ManagedExceptionText(exception) + "\nThe script won't run.");
			return;
		}

		m_onCreateMethod = m_scriptClass->GetMethod("OnCreate", 0);
		if (MonoMethod* onUpdate = m_scriptClass->GetMethod("OnUpdate", 1))
		{
			m_onUpdateThunk = (OnUpdateThunk)mono_method_get_unmanaged_thunk(onUpdate);
		}

		m_constructed = true;
	}

	ScriptInstance::~ScriptInstance()
	{
		LogRepeatedUpdateExceptions();

		// Must run before the object's domain is unloaded.
		if (m_gcHandle)
		{
			mono_gchandle_free(m_gcHandle);
		}
	}

	MonoObject* ScriptInstance::GetManagedMonoObject()
	{
		return mono_gchandle_get_target(m_gcHandle);
	}

	void ScriptInstance::InvokeOnCreate()
	{
		if (!m_onCreateMethod)
		{
			return;
		}

		MonoObject* exception = nullptr;
		m_scriptClass->InvokeMethod(GetManagedMonoObject(), m_onCreateMethod, nullptr, &exception);
		if (exception)
		{
			LogException(m_scriptClass->GetFullName() + ".OnCreate", ManagedExceptionText(exception));
		}
	}

	void ScriptInstance::InvokeOnUpdate(float ts)
	{
		if (!m_onUpdateThunk)
		{
			return;
		}

		// The thunk calls the method directly, without mono_runtime_invoke's argument array.
		// It catches any exception and stores it here.
		MonoException* exception = nullptr;
		m_onUpdateThunk(GetManagedMonoObject(), ts, &exception);
		if (!exception)
		{
			LogRepeatedUpdateExceptions();
			return;
		}

		std::string text = ManagedExceptionText((MonoObject*)exception);
		if (text == m_lastUpdateException)
		{
			m_repeatedUpdateExceptions++;
			return;
		}

		LogRepeatedUpdateExceptions();
		LogException(m_scriptClass->GetFullName() + ".OnUpdate", text);
		m_lastUpdateException = std::move(text);
	}

	void ScriptInstance::LogException(const std::string& source, const std::string& text) const
	{
		UG_CORE_ERROR("[C#] {0} threw on entity '{1}' ({2}): {3}", source, m_entityName, (uint64_t)m_entityID, text);
	}

	void ScriptInstance::LogRepeatedUpdateExceptions()
	{
		if (m_lastUpdateException.empty())
		{
			return;
		}

		if (m_repeatedUpdateExceptions > 0)
		{
			UG_CORE_ERROR("[C#] {0}.OnUpdate threw the same exception {1} more times on entity '{2}' ({3})",
				m_scriptClass->GetFullName(), m_repeatedUpdateExceptions, m_entityName, (uint64_t)m_entityID);
		}

		m_lastUpdateException.clear();
		m_repeatedUpdateExceptions = 0;
	}

	// The ID field of Uge.Entity, which holds the entity's UUID.
	static MonoClassField* GetEntityIDField()
	{
		MonoClass* entityClass = mono_class_from_name(s_data->CoreAssemblyImage, "Uge", "Entity");
		return entityClass ? mono_class_get_field_from_name(entityClass, "ID") : nullptr;
	}

	bool ScriptInstance::GetFieldValue(const std::string& name, ScriptFieldInstance& value)
	{
		const auto& fields = m_scriptClass->GetFields();
		auto it = fields.find(name);
		if (it == fields.end() || it->second.Type == ScriptFieldType::None)
		{
			return false;
		}

		const ScriptField& field = it->second;
		value = ScriptFieldInstance();
		value.Field = field;

		MonoObject* object = GetManagedMonoObject();
		switch (field.Type)
		{
			case ScriptFieldType::String:
			{
				// For a reference type, mono_field_get_value stores the reference.
				MonoString* string = nullptr;
				mono_field_get_value(object, field.ClassField, &string);
				if (string)
				{
					// Null for a string with no UTF-8 form, such as one with an unpaired surrogate.
					char* text = mono_string_to_utf8(string);
					value.SetString(text ? text : "");
					mono_free(text);
				}
				return true;
			}
			case ScriptFieldType::Entity:
			{
				MonoObject* entity = nullptr;
				mono_field_get_value(object, field.ClassField, &entity);
				MonoClassField* idField = GetEntityIDField();
				UUID entityID = 0;
				if (entity && idField)
				{
					mono_field_get_value(entity, idField, &entityID);
				}
				value.SetValue(entityID);
				return true;
			}
			default:
			{
				// Every other type is a value type of at most 16 bytes, copied as it is.
				mono_field_get_value(object, field.ClassField, value.m_dataBuffer);
				return true;
			}
		}
	}

	bool ScriptInstance::SetFieldValue(const std::string& name, const ScriptFieldInstance& value)
	{
		const auto& fields = m_scriptClass->GetFields();
		auto it = fields.find(name);
		if (it == fields.end() || it->second.Type == ScriptFieldType::None || it->second.Type != value.Field.Type)
		{
			return false;
		}

		const ScriptField& field = it->second;
		MonoObject* object = GetManagedMonoObject();
		switch (field.Type)
		{
			case ScriptFieldType::String:
			{
				// For a reference type, mono_field_set_value takes the reference itself.
				MonoString* string = mono_string_new(s_data->AppDomain, value.GetString().c_str());
				mono_field_set_value(object, field.ClassField, string);
				return true;
			}
			case ScriptFieldType::Entity:
			{
				const UUID entityID = value.GetValue<UUID>();
				MonoObject* entity = nullptr;
				if ((uint64_t)entityID != 0)
				{
					// A plain Uge.Entity, built the way ScriptInstance builds script objects.
					MonoMethod* constructor = s_data->EntityMonoClass.GetMethod(".ctor", 1);
					entity = constructor ? s_data->EntityMonoClass.Instantiate() : nullptr;
					if (entity)
					{
						UUID id = entityID;
						void* param = &id;
						MonoObject* exception = nullptr;
						s_data->EntityMonoClass.InvokeMethod(entity, constructor, &param, &exception);
						if (exception)
						{
							LogException("The Uge.Entity constructor", ManagedExceptionText(exception));
							entity = nullptr;
						}
					}
				}
				mono_field_set_value(object, field.ClassField, entity);
				return true;
			}
			default:
			{
				mono_field_set_value(object, field.ClassField, (void*)value.m_dataBuffer);
				return true;
			}
		}
	}

	void ScriptEngine::OnRuntimeStop()
	{

		s_data->SceneContext = nullptr;

		s_data->EntityInstances.clear();

		// Queued, so it runs after the scene has finished stopping. It still waits for the
		// assembly to stop changing, in case a build is writing it right now.
		if (s_data->ReloadAfterRuntimeStop)
		{
			s_data->ReloadAfterRuntimeStop = false;
			s_data->AppAssemblyReloadPending = true;
			Application::Get().SubmitToMainThreadQueue(ReloadAppAssemblyWhenUnchanged);
		}
	}

	void ScriptEngine::OnRuntimeStart(Scene* scene)
	{

		s_data->SceneContext = scene;
	}

	void ScriptEngine::OnCreateEntity(Entity entity)
	{

		const auto& sc = entity.GetComponent<ScriptComponent>();
		if (ScriptEngine::EntityClassExists(sc.ClassName))
		{
			UUID entityID = entity.GetUUID();
			Ref<ScriptInstance> instance = CreateRef<ScriptInstance>(s_data->EntityClasses[sc.ClassName], entity);
			if (!instance->IsConstructed())
			{
				// The constructor has logged why.
				return;
			}
			s_data->EntityInstances[entityID] = instance;

			if (s_data->EntityScriptFields.find(entityID) != s_data->EntityScriptFields.end())
			{
				const ScriptFieldMap& fieldMap = s_data->EntityScriptFields.at(entityID);
				const auto& classFields = instance->GetScriptClass()->GetFields();
				for (const auto& [name, fieldInstance] : fieldMap)
				{
					// Copied only into a field of the same type. If a reload changed the type, the
					// field keeps its default and the stored value is kept.
					auto it = classFields.find(name);
					if (it != classFields.end() && it->second.Type != fieldInstance.Field.Type)
					{
						UG_CORE_WARN("{0}.{1} is now {2} but its value was set as {3}, so the field starts from its default",
							sc.ClassName, name, Utils::ScriptFieldTypeToString(it->second.Type),
							Utils::ScriptFieldTypeToString(fieldInstance.Field.Type));
						continue;
					}

					instance->SetFieldValue(name, fieldInstance);
				}


			}

			instance->InvokeOnCreate();
		}
		else
		{
			// Warned once here; OnUpdateEntity skips the entity silently.
			if (sc.ClassName.empty())
			{
				UG_CORE_WARN("Entity '{0}' ({1}) has a Script component with no class; it won't run.",
					entity.GetName(), (uint64_t)entity.GetUUID());
			}
			else
			{
				UG_CORE_WARN("Entity '{0}' ({1}) has script class '{2}', which isn't in the script assembly; it won't run.",
					entity.GetName(), (uint64_t)entity.GetUUID(), sc.ClassName);
			}
		}
	}

	void ScriptEngine::OnDestroyEntity(UUID entityID)
	{
		if (!s_data)
		{
			return;
		}

		s_data->EntityInstances.erase(entityID);
	}

	void ScriptEngine::OnUpdateEntity(Entity entity, Timestep ts)
	{
		// Without an instance, OnCreateEntity has already warned; don't repeat it every frame.
		auto it = s_data->EntityInstances.find(entity.GetUUID());
		if (it != s_data->EntityInstances.end())
		{
			it->second->InvokeOnUpdate((float)ts);
		}


	}

	Scene* ScriptEngine::GetSceneContext()
	{

		return s_data->SceneContext;
	}

	Ref<ScriptInstance> ScriptEngine::GetEntityScriptInstance(UUID entityID)
	{

		auto it = s_data->EntityInstances.find(entityID);

		if (it == s_data->EntityInstances.end())
		{
			return nullptr;
		}

		return it->second;

	}

	MonoImage* ScriptEngine::GetCoreAssemblyImage()
	{



		return s_data->CoreAssemblyImage;
	}

	MonoObject* ScriptEngine::GetManagedInstance(UUID entityID)
	{
		auto it = s_data->EntityInstances.find(entityID);
		if (it == s_data->EntityInstances.end())
		{
			return nullptr;
		}

		return it->second->GetManagedMonoObject();
	}

}