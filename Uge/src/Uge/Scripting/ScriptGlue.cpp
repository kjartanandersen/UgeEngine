#include <ugpch.h>
#include "ScriptGlue.h"
#include "ScriptEngine.h"

#include "Uge/Core/UUID.h"
#include "Uge/Core/KeyCodes.h"
#include "Uge/Core/Input.h"
		  
#include "Uge/Scene/Scene.h"
#include "Uge/Scene/Entity.h"

#include <mono/jit/jit.h>
#include <mono/metadata/assembly.h>
#include <mono/metadata/class.h>
#include <mono/metadata/exception.h>
#include <mono/metadata/object.h>
#include <mono/metadata/reflection.h>

#include <glm/glm.hpp>

// Exported by the Mono library but missing from its public headers. Mono throws the exception
// in the calling C# method once the internal call returns. mono_raise_exception, the public
// alternative, is deprecated and never returns to the internal call, so destructors there
// wouldn't run.
// A script that calls an InternalCalls method through reflection (MethodInfo.Invoke) and gets
// one of these exceptions leaves a handle into the script domain on Mono's handle stack. Mono
// then asserts in handle.c the next time it unloads the domain. Called the normal way, through
// Entity and the component classes, nothing is left behind.
extern "C" void mono_set_pending_exception(MonoException* exception);

namespace Uge
{

	static std::unordered_map<MonoType*, std::function<bool(Entity)>> s_entityHasComponentFuncs;

#define UG_ADD_INTERNAL_CALL(Name) mono_add_internal_call("Uge.InternalCalls::" #Name, Name)

	// The internal calls below report a bad argument by throwing a C# exception through
	// mono_set_pending_exception, then return at once. Unless the script catches it, the
	// exception reaches the engine's call into the script (its constructor, OnCreate or
	// OnUpdate), which logs it with the C# stack trace.

	static void ThrowNoScene()
	{
		mono_set_pending_exception(mono_get_exception_invalid_operation("No scene is running."));
	}

	// The entity with this ID in the running scene. Without one, sets a pending
	// InvalidOperationException and returns an invalid entity.
	static Entity GetEntityOrThrow(UUID entityID)
	{
		Scene* scene = ScriptEngine::GetSceneContext();
		if (!scene)
		{
			ThrowNoScene();
			return {};
		}

		Entity entity = scene->GetEntityByUUID(entityID);
		if (!entity)
		{
			std::string message = (uint64_t)entityID == 0
				? std::string("The entity's ID is 0. A script object gets its ID after its constructor has run, and one created with new never gets one.")
				: "Entity " + std::to_string((uint64_t)entityID) + " doesn't exist; it may have been deleted.";
			mono_set_pending_exception(mono_get_exception_invalid_operation(message.c_str()));
		}

		return entity;
	}

	static MonoObject* GetScriptInstance(UUID entityID)
	{
		if (!GetEntityOrThrow(entityID))
		{
			return nullptr;
		}

		// Null for an entity without a script object, which Entity.As<T>() returns as null.
		return ScriptEngine::GetManagedInstance(entityID);
	}

	static bool Entity_HasComponent(UUID entityID, MonoReflectionType* componentType)
	{
		if (!componentType)
		{
			mono_set_pending_exception(mono_get_exception_argument_null("componentType"));
			return false;
		}

		Entity entity = GetEntityOrThrow(entityID);
		if (!entity)
		{
			return false;
		}

		MonoType* managedType = mono_reflection_type_get_type(componentType);
		auto it = s_entityHasComponentFuncs.find(managedType);
		if (it == s_entityHasComponentFuncs.end())
		{
			char* typeName = mono_type_get_name(managedType);
			std::string message = std::string(typeName) + " isn't a native component. HasComponent and GetComponent "
				"take the component classes in Uge-ScriptCore, each registered in ScriptGlue::RegisterComponents.";
			mono_free(typeName);
			mono_set_pending_exception(mono_get_exception_argument("T", message.c_str()));
			return false;
		}

		return it->second(entity);
	}

	static uint64_t Entity_FindEntityByName(MonoString* name)
	{
		if (!name)
		{
			mono_set_pending_exception(mono_get_exception_argument_null("name"));
			return 0;
		}

		Scene* scene = ScriptEngine::GetSceneContext();
		if (!scene)
		{
			ThrowNoScene();
			return 0;
		}

		// Null for a string with no UTF-8 form, such as one with an unpaired surrogate. No tag
		// can match it.
		char* nameUtf8 = mono_string_to_utf8(name);
		if (!nameUtf8)
		{
			return 0;
		}

		Entity entity = scene->FindEntityByName(nameUtf8);
		mono_free(nameUtf8);

		return entity ? (uint64_t)entity.GetUUID() : 0;
	}

	static void TransformComponent_GetTranslation(UUID entityID, glm::vec3* outTranslation)
	{
		Entity entity = GetEntityOrThrow(entityID);
		if (!entity)
		{
			*outTranslation = glm::vec3(0.0f);
			return;
		}

		*outTranslation = entity.GetComponent<TransformComponent>().Translation;
	}

	static void TransformComponent_SetTranslation(UUID entityID, glm::vec3* translation)
	{
		Entity entity = GetEntityOrThrow(entityID);
		if (!entity)
		{
			return;
		}

		entity.GetComponent<TransformComponent>().Translation = *translation;
	}



	static bool Input_IsKeyDown(KeyCode keycode)
	{
		return Input::IsKeyPressed(keycode);
	}

	void ScriptGlue::RegisterFunctions()
	{

		UG_ADD_INTERNAL_CALL(GetScriptInstance);
		UG_ADD_INTERNAL_CALL(Entity_HasComponent);
		UG_ADD_INTERNAL_CALL(Entity_FindEntityByName);

		UG_ADD_INTERNAL_CALL(TransformComponent_GetTranslation);
		UG_ADD_INTERNAL_CALL(TransformComponent_SetTranslation);
		
		
		UG_ADD_INTERNAL_CALL(Input_IsKeyDown);

	}

	// Makes Entity.HasComponent<T>() work for a component with a C# class. The name is
	// passed in, because typeid(T).name() differs between compilers.
	template<typename Component>
	static void RegisterComponent(std::string managedTypeName)
	{
		MonoType* managedType = mono_reflection_type_from_name(managedTypeName.data(), ScriptEngine::GetCoreAssemblyImage());
		if (!managedType)
		{
			UG_CORE_ERROR("Component type {0} is not in Uge-ScriptCore", managedTypeName);
			return;
		}

		s_entityHasComponentFuncs[managedType] = [](Entity entity) { return entity.HasComponent<Component>(); };
	}

	void ScriptGlue::RegisterComponents()
	{
		s_entityHasComponentFuncs.clear();

		// One line per component class in Uge-ScriptCore/Source/Uge/Scene/Components.cs.
		RegisterComponent<TransformComponent>("Uge.TransformComponent");
	}

}