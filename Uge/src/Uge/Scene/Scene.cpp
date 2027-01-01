#include <ugpch.h>
#include "Scene.h"

#include "Entity.h"
#include "Uge/Scene/Components.h"
#include "Uge/Scene/ScriptableEntity.h"
#include "Uge/Renderer/Renderer2D.h"
#include "Uge/Scripting/ScriptEngine.h"
#include "Uge/Asset/AssetManager.h"
#include "Uge/Renderer/ColorSpace.h"
#include "Uge/Physics/Physics.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>


namespace Uge
{
	template<typename T>
	struct DependentFalse : std::false_type {};

	namespace
	{
		constexpr float s_fixedTimeStep = 1.0f / 60.0f;
		constexpr int s_maxSubSteps = 4;

		struct BodyPose
		{
			glm::vec3 Position;
			glm::quat Rotation;
		};

		// Both are only on entities with a body, and only during Play. They aren't in
		// AllComponents, so copies of the scene and scene files leave them out.

		// A dynamic body before and after the last physics step.
		struct SimulatedPoses
		{
			BodyPose Previous;
			BodyPose Current;
		};

		// A kinematic body's entity in the last frame.
		struct KinematicPose
		{
			BodyPose LastFrame;
		};

		BodyPose PoseOf(const TransformComponent& transform)
		{
			return { transform.Translation, glm::quat(transform.Rotation) };
		}

		BodyPose Blend(const BodyPose& from, const BodyPose& to, float t)
		{
			return { from.Position + (to.Position - from.Position) * t, glm::slerp(from.Rotation, to.Rotation, t) };
		}

		// Gives the first sky light's environment to the mesh pass, or clears it when there is
		// none, since Model keeps it between frames.
		static void ApplySkyLight(entt::registry& registry)
		{
			auto skyLightView = registry.view<SkyLightComponent>();
			for (auto entity : skyLightView)
			{
				const SkyLightComponent& skyLight = skyLightView.get<SkyLightComponent>(entity);

				if (Ref<Environment> environment = AssetManager::GetAsset<Environment>(skyLight.Environment))
				{
					Model::SetEnvironment(environment, skyLight.Intensity);
					return;
				}
			}

			Model::SetEnvironment(nullptr);
		}

		// Gives the first directional light to the mesh pass, or clears it, like ApplySkyLight.
		static void ApplyDirectionalLight(entt::registry& registry)
		{
			auto lightView = registry.view<TransformComponent, DirectionalLightComponent>();
			for (auto [entity, transform, light] : lightView.each())
			{
				// Shines along the entity's local -Z, the way a camera looks.
				const glm::vec3 direction =
					glm::mat3(glm::toMat3(glm::quat(transform.Rotation))) * glm::vec3(0.0f, 0.0f, -1.0f);

				// The colour is sRGB; the renderer works in linear.
				Model::SetDirectionalLight(direction, SrgbToLinear(light.Color) * light.Intensity);
				return;
			}

			Model::SetDirectionalLight(glm::vec3(0.0f), glm::vec3(0.0f));
		}

		// The sky surrounds the camera, so the view keeps its rotation and drops its translation.
		static glm::mat4 SkyboxViewProjection(const glm::mat4& projection, const glm::mat4& view)
		{
			return projection * glm::mat4(glm::mat3(view));
		}

		constexpr float s_maxPhysicsValue = std::numeric_limits<float>::max();

		// Moves a value read from a physics component into [min, max], and warns, naming the
		// entity, when that changes it. NaN and infinity become the component's default.
		static void ClampPhysicsValue(float& value, float min, float max, float defaultValue,
			const std::string& entityTag, const char* component, const char* field)
		{
			const float clamped = std::isfinite(value) ? std::clamp(value, min, max) : defaultValue;

			// Also true when value is NaN.
			if (clamped != value)
			{
				UG_CORE_WARN("Scene: entity '{0}' has a {1} {2} of {3}; using {4}.",
					entityTag, component, field, value, clamped);
				value = clamped;
			}
		}

		static void ClampPhysicsMaterial(PhysicsMaterial& material, const std::string& entityTag, const char* component)
		{
			const PhysicsMaterial defaults;
			ClampPhysicsValue(material.Friction, 0.0f, s_maxPhysicsValue, defaults.Friction, entityTag, component, "Friction");
			ClampPhysicsValue(material.Restitution, 0.0f, 1.0f, defaults.Restitution, entityTag, component, "Restitution");
			ClampPhysicsValue(material.Density, MinColliderDensity, s_maxPhysicsValue, defaults.Density, entityTag, component, "Density");
		}
	}

	Scene::Scene()
	{
	}

	Scene::~Scene()
	{
	}

	template<typename... Component>
	static void CopyComponent(entt::registry& dst, entt::registry& src, const std::unordered_map<UUID, entt::entity>& enttMap)
	{
		([&]()
			{
				auto view = src.view<Component>();
				for (auto srcEntity : view)
				{
					entt::entity dstEntity = enttMap.at(src.get<IDComponent>(srcEntity).ID);

					auto& srcComponent = src.get<Component>(srcEntity);
					dst.emplace_or_replace<Component>(dstEntity, srcComponent);
				}
			}(), ...);
	}

	template<typename... Component>
	static void CopyComponent(ComponentGroup<Component...>, entt::registry& dst, entt::registry& src, const std::unordered_map<UUID, entt::entity>& enttMap)
	{
		CopyComponent<Component...>(dst, src, enttMap);
	}

	template<typename... Component>
	static void CopyComponentIfExists(Entity dst, Entity src)
	{
		([&]()
			{
				if (src.HasComponent<Component>())
					dst.AddOrReplaceComponent<Component>(src.GetComponent<Component>());
			}(), ...);
	}

	template<typename... Component>
	static void CopyComponentIfExists(ComponentGroup<Component...>, Entity dst, Entity src)
	{
		CopyComponentIfExists<Component...>(dst, src);
	}

	Ref<Scene> Scene::Copy(Ref<Scene> other)
	{
		Ref<Scene> newScene = CreateRef<Scene>();

		newScene->m_viewportWidth = other->m_viewportWidth;
		newScene->m_viewportHeight = other->m_viewportHeight;
		newScene->SetName(other->GetName());

		auto& srcSceneRegistry = other->m_registry;
		auto& dstSceneRegistry = newScene->m_registry;
		std::unordered_map<UUID, entt::entity> enttMap;

		auto idView = srcSceneRegistry.view<IDComponent>();
		for (auto e : idView)
		{
			UUID uuid = srcSceneRegistry.get<IDComponent>(e).ID;
			const auto& name = srcSceneRegistry.get<TagComponent>(e).Tag;
			Entity newEntity = newScene->CreateEntityWithUUID(uuid, name);
			enttMap[uuid] = (entt::entity)newEntity;
		}

		// IDComponent and TagComponent are set above; AllComponents leaves them out.
		CopyComponent(AllComponents{}, dstSceneRegistry, srcSceneRegistry, enttMap);

		return newScene;
	}

	Entity Scene::CreateEntity(const std::string& name)
	{
		return CreateEntityWithUUID(UUID(UUID::Generate()), name);
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, const std::string& name)
	{

		Entity entity = { m_registry.create(), this };
		entity.AddComponent<IDComponent>(uuid);
		entity.AddComponent<TransformComponent>();
		auto& tag = entity.AddComponent<TagComponent>();

		tag.Tag = name.empty() ? "Entity" : name;
		m_entityMap[uuid] = entity;

		return entity;


	}

	Entity Scene::GetEntityByUUID(UUID uuid)
	{

		if (m_entityMap.find(uuid) != m_entityMap.end())
		{

			return { m_entityMap.at(uuid), this };

		}

		return {  };
	}

	Entity Scene::FindEntityByName(std::string_view name)
	{

		auto view = m_registry.view<TagComponent>();

		for (auto entity : view)
		{
			const auto& tagComponent = view.get<TagComponent>(entity);
			if (name == tagComponent.Tag)
			{
				return Entity{ entity, this };
			}

		}

		return {};

	}

	void Scene::DestroyEntity(Entity entity)
	{

		// Read before the entity is destroyed and released after, so ReleaseMeshIfUnused
		// doesn't count this entity.
		AssetHandle mesh = entity.HasComponent<MeshComponent>()
			? entity.GetComponent<MeshComponent>().Mesh
			: AssetHandle(0);


		AssetHandle meshCollider = entity.HasComponent<MeshColliderComponent>()
			? entity.GetComponent<MeshColliderComponent>().Mesh
			: AssetHandle(0);

		// Read here because the IDComponent may go before the ScriptComponent.
		if (m_isRunning)
		{
			ScriptEngine::OnDestroyEntity(entity.GetUUID());
		}
		else
		{
			// During Play the stored field values stay, because the editor scene's entity has
			// the same UUID.
			ScriptEngine::RemoveScriptFieldMap(entity.GetUUID());
		}

		m_entityMap.erase(entity.GetUUID());
		m_registry.destroy(entity);

		ReleaseMeshIfUnused(mesh);
		ReleaseMeshIfUnused(meshCollider);

	}

	void Scene::ReleaseMeshIfUnused(AssetHandle mesh)
	{

		if (!mesh || m_isRunning)
		{
			return;
		}

		auto view = m_registry.view<MeshComponent>();
		for (auto entity : view)
		{
			if (view.get<MeshComponent>(entity).Mesh == mesh)
			{
				return;
			}
		}

		auto colliderView = m_registry.view<MeshColliderComponent>();
		for (auto entity : colliderView)
		{
			if (colliderView.get<MeshColliderComponent>(entity).Mesh == mesh)
				return;
		}

		AssetManager::DeleteAsset(mesh);

	}

	

	void Scene::OnRuntimeStart()
	{
		m_isRunning = true;
		m_registry.on_destroy<RigidbodyComponent>().connect<&Scene::OnRigidbodyDestroyed>(*this);
		m_registry.on_destroy<ScriptComponent>().connect<&Scene::OnScriptDestroyed>(*this);
		m_registry.on_destroy<NativeScriptComponent>().connect<&Scene::OnNativeScriptDestroyed>(*this);

		// Physics first, so scripts can use it from OnCreate.
		{
			PhysicsSceneDesc desc;
			m_physicsScene = Physics::CreateScene(desc);

			auto view = m_registry.view<TransformComponent, RigidbodyComponent>();
			for (auto e : view)
			{
				Entity entity = { e, this };
				CreatePhysicsBody(entity);
			}

			m_physicsScene->OptimizeBroadPhase();
		}

		{
			ScriptEngine::OnRuntimeStart(this);

			auto view = m_registry.view<ScriptComponent>();
			for (auto e : view)
			{
				Entity entity = { e, this };
				ScriptEngine::OnCreateEntity(entity);
			}
		}

	}

	void Scene::OnRuntimeStop()
	{
		m_registry.on_destroy<RigidbodyComponent>().disconnect<&Scene::OnRigidbodyDestroyed>(*this);
		m_registry.on_destroy<ScriptComponent>().disconnect<&Scene::OnScriptDestroyed>(*this);
		m_registry.on_destroy<NativeScriptComponent>().disconnect<&Scene::OnNativeScriptDestroyed>(*this);

		// Native script objects only exist during Play.
		for (auto e : m_registry.view<NativeScriptComponent>())
		{
			OnNativeScriptDestroyed(m_registry, e);
		}
		m_isRunning = false;
		ScriptEngine::OnRuntimeStop();

		m_physicsScene.reset();
		m_physicsAccumulator = 0.0f;
		m_registry.clear<SimulatedPoses, KinematicPose>();

	}

	void Scene::OnUpdateRuntime(Timestep ts)
	{

		if (!m_isPaused || m_stepFrames-- > 0)
		{

			UpdatePhysics(ts);

			{
				UG_PROFILE_SCOPE("Scene Scripts (C#)");
				auto view = m_registry.view<ScriptComponent>();
				for (auto e : view)
				{
					Entity entity = { e, this };
					ScriptEngine::OnUpdateEntity(entity, ts);
				}
			}

			{
				UG_PROFILE_SCOPE("Scene Scripts (native)");
				m_registry.view<NativeScriptComponent>().each([this, ts](auto entity, auto& nsc)
					{
						// Created on the first update, so a component added during Play starts too.
						if (!nsc.Instance && nsc.InstantiateScript)
						{
							nsc.Instance = nsc.InstantiateScript();
							nsc.Instance->m_entity = Entity{ entity, this };
							nsc.Instance->OnCreate();
						}

						if (nsc.Instance)
						{
							nsc.Instance->OnUpdate(ts);
						}
					});
			}
		}
		

		OnRenderUpdateRuntime();

	}

	void Scene::UpdatePhysics(Timestep ts)
	{
		UG_PROFILE_SCOPE("Scene Physics");

		const float unsimulatedTime = m_physicsAccumulator;
		m_physicsAccumulator += ts.GetSeconds();

		int steps = 0;
		while (m_physicsAccumulator >= s_fixedTimeStep && steps < s_maxSubSteps)
		{
			m_physicsAccumulator -= s_fixedTimeStep;
			++steps;
		}

		// After a hitch, drop the steps that didn't fit, or every frame after it would run
		// s_maxSubSteps too. The fraction of a step stays.
		if (m_physicsAccumulator >= s_fixedTimeStep)
		{
			m_physicsAccumulator = std::fmod(m_physicsAccumulator, s_fixedTimeStep);
		}

		// The frame time, less what a hitch dropped.
		const float frameTime = steps * s_fixedTimeStep + m_physicsAccumulator - unsimulatedTime;

		auto kinematicBodies = m_registry.view<TransformComponent, RigidbodyComponent, KinematicPose>();
		auto dynamicBodies = m_registry.view<TransformComponent, RigidbodyComponent, SimulatedPoses>();

		for (int step = 1; step <= steps; ++step)
		{
			// How far into the frame this step ends. Each kinematic body moves to where its
			// entity was at that time, so its speed doesn't depend on the frame rate.
			const float t = glm::clamp((step * s_fixedTimeStep - unsimulatedTime) / frameTime, 0.0f, 1.0f);
			for (auto [e, transform, rb, kinematic] : kinematicBodies.each())
			{
				const BodyPose target = Blend(kinematic.LastFrame, PoseOf(transform), t);
				m_physicsScene->MoveKinematic(rb.RuntimeBody, target.Position, target.Rotation, s_fixedTimeStep);
			}

			m_physicsScene->Step(s_fixedTimeStep);

			for (auto [e, transform, rb, simulated] : dynamicBodies.each())
			{
				simulated.Previous = simulated.Current;
				m_physicsScene->GetTransform(rb.RuntimeBody, simulated.Current.Position, simulated.Current.Rotation);
			}
		}

		for (auto [e, transform, rb, kinematic] : kinematicBodies.each())
		{
			kinematic.LastFrame = PoseOf(transform);
		}

		// Blended even when no step ran, so a dynamic body moves in every frame.
		const float alpha = m_physicsAccumulator / s_fixedTimeStep;
		for (auto [e, transform, rb, simulated] : dynamicBodies.each())
		{
			const BodyPose pose = Blend(simulated.Previous, simulated.Current, alpha);
			transform.Translation = pose.Position;
			transform.Rotation = glm::eulerAngles(pose.Rotation);
		}

		m_physicsScene->ConsumeContactEvents(m_contactEvents);
		// TODO: send m_contactEvents to the scripts.
	}

	void Scene::OnRenderUpdateRuntime()
	{


		Camera* mainCam = nullptr;
		glm::mat4 mainTransform;
		{
			auto view = m_registry.view<TransformComponent, CameraComponent>();
			for (auto [entity, transform, camera] : view.each())
			{

				//auto [transform, camera] = view.get<TransformComponent, CameraComponent>(entity);

				if (camera.Primary)
				{

					mainCam = &camera.Cam;
					mainTransform = transform.GetTransform();
					break;
				}

			}
		}

		if (mainCam)
		{
			const glm::mat4 view = glm::inverse(mainTransform);
			const glm::mat4 viewProjection = mainCam->GetProjection() * view;

			ApplySkyLight(m_registry);
			ApplyDirectionalLight(m_registry);
			Model::BeginScene(viewProjection, glm::vec3(mainTransform[3]));
			{
				UG_PROFILE_SCOPE("Scene Meshes");
				auto meshView = m_registry.view<TransformComponent, MeshComponent>();
				for (auto [entity, transform, mesh] : meshView.each())
				{
					if (mesh.Mesh)
					{
						Ref<Model> model = AssetManager::GetAsset<Model>(mesh.Mesh);
						if (model)
						{
							model->Draw(transform.GetTransform(), (int)entity);
						}
					}
				}
			}

			Model::DrawSkybox(SkyboxViewProjection(mainCam->GetProjection(), view));

			Model::EndScene();

			Renderer2D::BeginScene(mainCam->GetProjection(), mainTransform);
			{
				UG_PROFILE_SCOPE("Scene Renderer Draw");
				{
					auto group = m_registry.group<TransformComponent>(entt::get<SpriteRendererComponent>);
					for (auto ent : group)
					{
						auto [transform, sprite] = group.get<TransformComponent, SpriteRendererComponent>(ent);

						Renderer2D::DrawSprite(transform.GetTransform(), sprite);

					}

				}

				// Draw Text
				{
					auto textView = m_registry.view<TransformComponent, TextComponent>();
					for (auto [entity, transform, text] : textView.each())
					{
						Renderer2D::DrawString(text.TextString, transform.GetTransform(), text);

					}

				}

				Renderer2D::EndScene();

			}
		}

	}

	void Scene::CreatePhysicsBody(Entity entity)
	{
		if (!entity.HasComponent<RigidbodyComponent>())
		{
			UG_CORE_ASSERT(false, "(Scene::CreatePhysicsBody) - Entity does not have rigid body component!");
			return;
		}

		const TransformComponent& tc = entity.GetComponent<TransformComponent>();
		RigidbodyComponent& rc = entity.GetComponent<RigidbodyComponent>();
		const std::string& tag = entity.GetComponent<TagComponent>().Tag;
		BodyDesc bodyDesc;

		// Hand-edited files and scripts don't go through the editor's limits, so the values
		// are checked here. The component keeps the value as written.
		std::vector<ColliderDesc> colliderDescs;
		colliderDescs.reserve(4);

		if (entity.HasComponent<BoxColliderComponent>())
		{
			const BoxColliderComponent& bc = entity.GetComponent<BoxColliderComponent>();

			BoxShapeDesc boxShapeDesc;
			boxShapeDesc.HalfExtents = bc.HalfExtents;
			const char* axisNames[] = { "HalfExtents.x", "HalfExtents.y", "HalfExtents.z" };
			for (int axis = 0; axis < 3; axis++)
			{
				ClampPhysicsValue(boxShapeDesc.HalfExtents[axis], MinColliderSize, s_maxPhysicsValue,
					BoxColliderComponent().HalfExtents[axis], tag, "Box Collider", axisNames[axis]);
			}

			ColliderDesc colliderDesc;
			colliderDesc.IsTrigger = bc.IsTrigger;
			colliderDesc.Material = bc.Material;
			ClampPhysicsMaterial(colliderDesc.Material, tag, "Box Collider");
			colliderDesc.Offset = bc.Offset;
			colliderDesc.Shape = boxShapeDesc;

			colliderDescs.push_back(colliderDesc);

		}

		if (entity.HasComponent<SphereColliderComponent>())
		{
			const SphereColliderComponent& sc = entity.GetComponent<SphereColliderComponent>();

			SphereShapeDesc sphereShapeDesc;
			sphereShapeDesc.Radius = sc.Radius;
			ClampPhysicsValue(sphereShapeDesc.Radius, MinColliderSize, s_maxPhysicsValue,
				SphereColliderComponent().Radius, tag, "Sphere Collider", "Radius");

			ColliderDesc colliderDesc;
			colliderDesc.IsTrigger = sc.IsTrigger;
			colliderDesc.Material = sc.Material;
			ClampPhysicsMaterial(colliderDesc.Material, tag, "Sphere Collider");
			colliderDesc.Offset = sc.Offset;
			colliderDesc.Shape = sphereShapeDesc;

			colliderDescs.push_back(colliderDesc);

		}

		if (entity.HasComponent<CapsuleColliderComponent>())
		{
			const CapsuleColliderComponent& cc = entity.GetComponent<CapsuleColliderComponent>();

			// A half height of 0 is allowed: Jolt makes a sphere.
			CapsuleShapeDesc capsuleShapeDesc;
			capsuleShapeDesc.HalfHeight = cc.HalfHeight;
			capsuleShapeDesc.Radius = cc.Radius;
			ClampPhysicsValue(capsuleShapeDesc.HalfHeight, 0.0f, s_maxPhysicsValue,
				CapsuleColliderComponent().HalfHeight, tag, "Capsule Collider", "HalfHeight");
			ClampPhysicsValue(capsuleShapeDesc.Radius, MinColliderSize, s_maxPhysicsValue,
				CapsuleColliderComponent().Radius, tag, "Capsule Collider", "Radius");

			ColliderDesc colliderDesc;
			colliderDesc.IsTrigger = cc.IsTrigger;
			colliderDesc.Material = cc.Material;
			ClampPhysicsMaterial(colliderDesc.Material, tag, "Capsule Collider");
			colliderDesc.Offset = cc.Offset;
			colliderDesc.Shape = capsuleShapeDesc;

			colliderDescs.push_back(colliderDesc);

		}

		if (entity.HasComponent<MeshColliderComponent>())
		{
			const MeshColliderComponent& mc = entity.GetComponent<MeshColliderComponent>();

			// A triangle mesh only works on a static body, and has no volume to derive a mass
			// from. A body that moves gets a convex hull, so it still collides.
			const bool convex = mc.Convex || rc.Type != BodyType::Static;
			if (convex != mc.Convex)
			{
				UG_CORE_WARN("Scene: entity '{0}' has a triangle-mesh collider, which needs a Static body; using a convex hull.", tag);
			}

			MeshShapeDesc meshShapeDesc;
			if (Ref<Model> model = mc.Mesh ? AssetManager::GetAsset<Model>(mc.Mesh) : nullptr)
			{
				meshShapeDesc.Shape = model->GetCollisionShape(convex);
			}

			if (!meshShapeDesc.Shape)
			{
				UG_CORE_WARN("Scene: entity '{0}' has a mesh collider with no usable geometry; skipped.", tag);
			}
			else
			{
				ColliderDesc colliderDesc;
				colliderDesc.IsTrigger = mc.IsTrigger;
				colliderDesc.Material = mc.Material;
				ClampPhysicsMaterial(colliderDesc.Material, tag, "Mesh Collider");
				colliderDesc.Offset = mc.Offset;
				colliderDesc.Shape = std::move(meshShapeDesc);

				colliderDescs.push_back(std::move(colliderDesc));
			}
		}

		const RigidbodyComponent defaults;
		bodyDesc.Mass			= rc.Mass;
		bodyDesc.LinearDamping	= rc.LinearDamping;
		bodyDesc.AngularDamping = rc.AngularDamping;
		bodyDesc.GravityFactor	= rc.GravityFactor;
		ClampPhysicsValue(bodyDesc.Mass, 0.0f, s_maxPhysicsValue, defaults.Mass, tag, "Rigidbody", "Mass");
		ClampPhysicsValue(bodyDesc.LinearDamping, 0.0f, s_maxPhysicsValue, defaults.LinearDamping, tag, "Rigidbody", "LinearDamping");
		ClampPhysicsValue(bodyDesc.AngularDamping, 0.0f, s_maxPhysicsValue, defaults.AngularDamping, tag, "Rigidbody", "AngularDamping");
		ClampPhysicsValue(bodyDesc.GravityFactor, -s_maxPhysicsValue, s_maxPhysicsValue, defaults.GravityFactor, tag, "Rigidbody", "GravityFactor");

		bodyDesc.Colliders		= std::move(colliderDescs);
		bodyDesc.FixedRotation	= rc.FixedRotation;
		bodyDesc.Layer			= rc.Layer;
		bodyDesc.Position		= tc.Translation;
		bodyDesc.Rotation		= tc.Rotation;
		bodyDesc.Scale			= tc.Scale;
		bodyDesc.Type			= rc.Type;
		bodyDesc.UserData		= entity.GetUUID();

		rc.RuntimeBody =  m_physicsScene->CreateBody(bodyDesc);
		if (!rc.RuntimeBody.IsValid())
		{
			return;
		}

		// A static body gets neither, so UpdatePhysics doesn't visit it.
		const BodyPose pose = PoseOf(tc);
		if (rc.Type == BodyType::Dynamic)
		{
			m_registry.emplace_or_replace<SimulatedPoses>(entity, SimulatedPoses{ pose, pose });
		}
		else if (rc.Type == BodyType::Kinematic)
		{
			m_registry.emplace_or_replace<KinematicPose>(entity, KinematicPose{ pose });
		}

	}

	void Scene::OnRigidbodyDestroyed(entt::registry& registry, entt::entity entity)
	{
		RigidbodyComponent& rigidbody = registry.get<RigidbodyComponent>(entity);
		if (m_physicsScene && rigidbody.RuntimeBody.IsValid())
		{
			m_physicsScene->DestroyBody(rigidbody.RuntimeBody);
			rigidbody.RuntimeBody = {};
		}
		registry.remove<SimulatedPoses, KinematicPose>(entity);
	}

	void Scene::OnScriptDestroyed(entt::registry& registry, entt::entity entity)
	{
		// With the whole entity destroyed, the IDComponent may be gone already;
		// DestroyEntity has removed the script object then.
		if (const IDComponent* id = registry.try_get<IDComponent>(entity))
		{
			ScriptEngine::OnDestroyEntity(id->ID);
		}
	}

	void Scene::OnNativeScriptDestroyed(entt::registry& registry, entt::entity entity)
	{
		NativeScriptComponent& nsc = registry.get<NativeScriptComponent>(entity);
		if (nsc.Instance)
		{
			nsc.Instance->OnDestroy();
			nsc.DestroyScript(&nsc);
		}
	}

	void Scene::OnUpdateEditor(Timestep /*ts*/, EditorCamera& camera)
	{

		// Draw Meshes
		ApplySkyLight(m_registry);
		ApplyDirectionalLight(m_registry);
		Model::BeginScene(camera.GetViewProjection(), camera.GetPosition());
		{
			UG_PROFILE_SCOPE("Scene Meshes");
			auto meshView = m_registry.view<TransformComponent, MeshComponent>();
			for (auto [entity, transform, mesh] : meshView.each())
			{
				if (mesh.Mesh)
				{
					Ref<Model> model = AssetManager::GetAsset<Model>(mesh.Mesh);
					if (model)
					{
						model->Draw(transform.GetTransform(), (int)entity);
					}
				}
			}
		}

		// After the opaque meshes, so depth testing hides the sky they cover, and before
		// EndScene, so transparent surfaces blend over it.
		Model::DrawSkybox(SkyboxViewProjection(camera.GetProjection(), camera.GetViewMatrix()));

		Model::EndScene();

		Renderer2D::BeginScene(camera);
		{
			UG_PROFILE_SCOPE("Scene Renderer Draw");

			// Draw Sprites
			{
				auto group = m_registry.group<TransformComponent>(entt::get<SpriteRendererComponent>);
				for (auto ent : group)
				{
					auto [transform, sprite] = group.get<TransformComponent, SpriteRendererComponent>(ent);

					Renderer2D::DrawSprite(transform.GetTransform(), sprite, (int)ent);

				}
			}

			// Draw Text
			{
				auto textView = m_registry.view<TransformComponent, TextComponent>();
				for (auto [entity, transform, text] : textView.each())
				{
					Renderer2D::DrawString(text.TextString, transform.GetTransform(), text, (int)entity);

				}

			}
			
			
		
		}
		Renderer2D::EndScene();

	}

	void Scene::OnViewportResize(uint32_t width, uint32_t height)
	{
		if (m_viewportWidth == width && m_viewportHeight == height)
		{
			return;
		}

		m_viewportWidth = width;
		m_viewportHeight = height;

		{
			auto view = m_registry.view<CameraComponent>();
			for (auto [entity, camComp] : view.each())
			{

				if (!camComp.FixedAspectRatio)
				{

					camComp.Cam.SetViewportSize(width, height);

				}


			}


		}


	}

	Entity Scene::GetPrimaryCameraEntity()
	{

		auto view = m_registry.view<CameraComponent>();

		for (auto camEntity : view)
		{
			const auto& camera = view.get<CameraComponent>(camEntity);
			if (camera.Primary)
			{
				return Entity{ camEntity, this };
			}
		
		}

		return {};
	}

	void Scene::Step(int frames)
	{

		m_stepFrames = frames;

	}

	Entity Scene::DuplicateEntity(Entity entity)
	{

		std::string name = entity.GetName();
		Entity newEnt = CreateEntity(name);
		CopyComponentIfExists(AllComponents{}, newEnt, entity);

		// Field values are kept by UUID, so the copy needs its own.
		if (entity.HasComponent<ScriptComponent>())
		{
			ScriptFieldMap* fields = ScriptEngine::GetScriptFieldMap(entity.GetUUID());
			if (fields && !fields->empty())
			{
				ScriptFieldMap copy = *fields;
				*ScriptEngine::GetScriptFieldMap(newEnt.GetUUID()) = std::move(copy);
			}
		}

		return newEnt;

	}

	template<typename T>
	void Scene::OnComponentAdded(Entity /*entity*/, T& /*component*/)
	{

		static_assert(DependentFalse<T>::value, "Unsupported component type");

	}

	template<>
	void Scene::OnComponentAdded<IDComponent>(Entity /*entity*/, IDComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<TransformComponent>(Entity /*entity*/, TransformComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<CameraComponent>(Entity /*entity*/, CameraComponent& component)
	{

		if (m_viewportWidth > 0 && m_viewportHeight > 0)
		{
			component.Cam.SetViewportSize(m_viewportWidth, m_viewportHeight);
		}

	}

	template<>
	void Scene::OnComponentAdded<SpriteRendererComponent>(Entity /*entity*/, SpriteRendererComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<MeshComponent>(Entity /*entity*/, MeshComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<TagComponent>(Entity /*entity*/, TagComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<NativeScriptComponent>(Entity /*entity*/, NativeScriptComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<ScriptComponent>(Entity /*entity*/, ScriptComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<TextComponent>(Entity /*entity*/, TextComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<SkyLightComponent>(Entity /*entity*/, SkyLightComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<DirectionalLightComponent>(Entity entity, DirectionalLightComponent& /*component*/)
	{
		// Untouched, the light would shine horizontally and seem to light nothing, so aim it
		// down and to the side, like the sun. A rotation already set is kept.
		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		if (transform.Rotation == glm::vec3(0.0f))
		{
			transform.Rotation = glm::vec3(glm::radians(-50.0f), glm::radians(-30.0f), 0.0f);
		}
	}

	template<>
	void Scene::OnComponentAdded<RigidbodyComponent>(Entity /*entity*/, RigidbodyComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<BoxColliderComponent>(Entity /*entity*/, BoxColliderComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<SphereColliderComponent>(Entity /*entity*/, SphereColliderComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<CapsuleColliderComponent>(Entity /*entity*/, CapsuleColliderComponent& /*component*/)
	{
	}

	template<>
	void Scene::OnComponentAdded<MeshColliderComponent>(Entity /*entity*/, MeshColliderComponent& /*component*/)
	{
	}






}


