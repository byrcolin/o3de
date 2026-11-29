/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include "UiGameEntityContext.h"
#include <AzCore/Serialization/Utils.h>
#include <AzCore/Serialization/IdUtils.h>
#include <Shine/Bus/UiCanvasBus.h>
#include <Shine/Bus/UiElementBus.h>
#include <Shine/Bus/UiTransformBus.h>
#include <Shine/Bus/UiTransform2dBus.h>
#include <Shine/UiComponentTypes.h>

////////////////////////////////////////////////////////////////////////////////////////////////////
UiGameEntityContext::UiGameEntityContext(AZ::EntityId canvasEntityId)
    : m_canvasEntityId(canvasEntityId)
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////
UiGameEntityContext::~UiGameEntityContext()
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::HandleLoadedEntities(const AZStd::vector<AZ::Entity*>& entities, bool remapIds, AZStd::unordered_map<AZ::EntityId, AZ::EntityId>* idRemapTable)
{
    AZ_Assert(m_entityOwnershipService->IsInitialized(), "The context has not been initialized.");

    auto* simpleService = static_cast<UiSimpleEntityOwnershipService*>(m_entityOwnershipService.get());
    simpleService->LoadEntities(entities, remapIds, idRemapTable);

    AzFramework::EntityList allEntities;
    m_entityOwnershipService->GetAllEntities(allEntities);

    InitializeEntities(allEntities);

    return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AZ::Entity* UiGameEntityContext::CreateUiEntity(const char* name)
{
    AZ::Entity* entity = CreateEntity(name);

    if (entity)
    {
        // we don't currently do anything extra here, UI entities are not automatically
        // Init'ed and Activate'd when they are created. We wait until the required components
        // are added before Init and Activate
    }

    return entity;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::AddUiEntity(AZ::Entity* entity)
{
    AZ_Assert(entity, "Supplied entity is invalid.");

    AddEntity(entity);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::AddUiEntities(const AzFramework::EntityList& entities)
{
    for ([[maybe_unused]] AZ::Entity* entity : entities)
    {
        AZ_Assert(!AzFramework::EntityIdContextQueryBus::MultiHandler::BusIsConnectedId(entity->GetId()), "Entity already in context.");
    }

    // AddEntities also registers the entities with this context
    m_entityOwnershipService->AddEntities(entities);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::CloneUiEntities(const AZStd::vector<AZ::EntityId>& sourceEntities, AzFramework::EntityList& resultEntities)
{
    resultEntities.clear();

    AzFramework::EntityList sourceEntityList;
    for (const AZ::EntityId& id : sourceEntities)
    {
        AZ::Entity* entity = nullptr;
        AZ::ComponentApplicationBus::BroadcastResult(entity, &AZ::ComponentApplicationBus::Events::FindEntity, id);
        if (entity)
        {
            sourceEntityList.push_back(entity);
        }
    }

    if (!UiEntityCloneContainer::CloneEntities(sourceEntityList, resultEntities))
    {
        AZ_Error("UiEntityContext", false, "Failed to clone source entities.");
        return false;
    }

    AddUiEntities(resultEntities);

    return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::DestroyUiEntity(AZ::EntityId entityId)
{
    return EntityContext::DestroyEntityById(entityId);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::DestroyEntity(AZ::Entity* entity)
{
    AZ_Assert(entity, "Invalid entity passed to DestroyEntity");
    AZ_Assert(m_entityOwnershipService->IsInitialized(), "The context has not been initialized.");

    AzFramework::EntityContextId owningContextId = AzFramework::EntityContextId::CreateNull();
    AzFramework::EntityIdContextQueryBus::EventResult(
        owningContextId, entity->GetId(), &AzFramework::EntityIdContextQueryBus::Events::GetOwningContextId);
    AZ_Assert(owningContextId == m_contextId, "Entity does not belong to this context, and therefore can not be safely destroyed by this context.");

    if (owningContextId == m_contextId)
    {
        HandleEntitiesRemoved({ entity->GetId() });
        m_entityOwnershipService->DestroyEntity(entity);
        return true;
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::InitUiContext()
{
    m_entityOwnershipService = AZStd::make_unique<UiSimpleEntityOwnershipService>(GetContextId(), GetSerializeContext());
    InitContext();

    UiEntityContextRequestBus::Handler::BusConnect(GetContextId());
    UiGameEntityContextBus::Handler::BusConnect(GetContextId());
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::DestroyUiContext()
{
    UiEntityContextRequestBus::Handler::BusDisconnect();
    UiGameEntityContextBus::Handler::BusDisconnect();
    AZ::Data::AssetBus::MultiHandler::BusDisconnect();
    AZ::TickBus::Handler::BusDisconnect();

    // Spawns still in flight are dropped along with the canvas they were going into
    m_pendingSpawns.clear();

    DestroyContext();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::SaveToStreamForGame(AZ::IO::GenericStream& stream, AZ::DataStream::StreamType streamType)
{
    AzFramework::EntityList allEntities;
    m_entityOwnershipService->GetAllEntities(allEntities);

    return AZ::Utils::SaveObjectToStream(stream, streamType, &allEntities);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::SaveCanvasEntityToStreamForGame(AZ::Entity* canvasEntity, AZ::IO::GenericStream& stream, AZ::DataStream::StreamType streamType)
{
    if (!canvasEntity)
    {
        return false;
    }

    return AZ::Utils::SaveObjectToStream<AZ::Entity>(stream, streamType, canvasEntity);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::OnContextEntitiesAdded(const AzFramework::EntityList& entities)
{
    EntityContext::OnContextEntitiesAdded(entities);

    InitializeEntities(entities);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::InitializeEntities(const AzFramework::EntityList& entities)
{
    // UI entities are now automatically activated on creation

    for (AZ::Entity* entity : entities)
    {
        if (entity->GetState() == AZ::Entity::State::Constructed)
        {
            entity->Init();
        }
    }

    for (AZ::Entity* entity : entities)
    {
        if (entity->GetState() == AZ::Entity::State::Init)
        {
            entity->Activate();
        }
    }
}

//////////////////////////////////////////////////////////////////////////
bool UiGameEntityContext::ValidateEntitiesAreValidForContext(const AzFramework::EntityList& entities)
{
    // All entities being loaded in the UI context should
    // have the UiElementComponent on them.
    for (AZ::Entity* entity : entities)
    {
        if (!entity->FindComponent(Shine::UiElementComponentUuid))
        {
            return false;
        }
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
UiSpawnId UiGameEntityContext::SpawnSpawnable(
    const AZ::Data::Asset<AzFramework::Spawnable>& spawnableAsset, const AZ::Vector2& position, bool isViewportPosition,
    AZ::Entity* parent)
{
    if (!spawnableAsset.GetId().IsValid())
    {
        return InvalidUiSpawnId;
    }

    // The caller's handle may hold no data (UiSpawnerComponent's is NoLoad), so take a loading reference in that
    // case. The pending spawn holds the reference, which keeps the asset alive until the spawn is done.
    AZ::Data::Asset<AzFramework::Spawnable> loadingAsset = spawnableAsset;
    if (!loadingAsset.Get())
    {
        loadingAsset = AZ::Data::AssetManager::Instance().GetAsset<AzFramework::Spawnable>(
            spawnableAsset.GetId(), AZ::Data::AssetLoadBehavior::Default);
    }

    UiSpawnId spawnId = m_nextSpawnId++;
    PendingSpawn& pending = m_pendingSpawns.emplace(spawnId, PendingSpawn(loadingAsset, position, isViewportPosition, parent)).first->second;

    // A spawn never completes inside this call: the caller connects to UiGameEntityContextSpawnResultsBus with
    // the returned id after we return. Results are sent from OnTick, even when the asset is already loaded.
    if (loadingAsset.IsReady())
    {
        pending.m_state = PendingSpawn::State::Ready;
        AZ::TickBus::Handler::BusConnect();
    }
    else if (loadingAsset.IsError())
    {
        pending.m_state = PendingSpawn::State::Failed;
        AZ::TickBus::Handler::BusConnect();
    }
    else
    {
        // Connecting can call OnAssetReady/OnAssetError right away if the asset finished loading in the meantime.
        // Those only mark the spawn, so nothing is processed before we return.
        AZ::Data::AssetBus::MultiHandler::BusConnect(loadingAsset.GetId());
    }

    return spawnId;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::OnAssetReady(AZ::Data::Asset<AZ::Data::AssetData> asset)
{
    OnSpawnableLoadFinished(asset.GetId(), true);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::OnAssetError(AZ::Data::Asset<AZ::Data::AssetData> asset)
{
    OnSpawnableLoadFinished(asset.GetId(), false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::OnSpawnableLoadFinished(const AZ::Data::AssetId& assetId, bool succeeded)
{
    AZ::Data::AssetBus::MultiHandler::BusDisconnect(assetId);

    // Every spawn of this asset that is waiting on it finishes, not just the first one
    for (auto& [spawnId, pending] : m_pendingSpawns)
    {
        if (pending.m_state == PendingSpawn::State::Loading && pending.m_asset.GetId() == assetId)
        {
            pending.m_state = succeeded ? PendingSpawn::State::Ready : PendingSpawn::State::Failed;
        }
    }

    AZ::TickBus::Handler::BusConnect();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::OnTick([[maybe_unused]] float deltaTime, [[maybe_unused]] AZ::ScriptTimePoint time)
{
    ProcessFinishedSpawns();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::ProcessFinishedSpawns()
{
    // Collect the ids first: notifications can start new spawns or destroy entities, which changes m_pendingSpawns
    AZStd::vector<UiSpawnId> finishedSpawns;
    for (const auto& [spawnId, pending] : m_pendingSpawns)
    {
        if (pending.m_state != PendingSpawn::State::Loading)
        {
            finishedSpawns.push_back(spawnId);
        }
    }

    // Complete spawns in the order they were requested
    AZStd::sort(finishedSpawns.begin(), finishedSpawns.end());

    for (UiSpawnId spawnId : finishedSpawns)
    {
        auto it = m_pendingSpawns.find(spawnId);
        if (it == m_pendingSpawns.end())
        {
            continue;
        }

        const AzFramework::Spawnable* spawnable = it->second.m_asset.Get();
        if (it->second.m_state == PendingSpawn::State::Ready && spawnable)
        {
            ProcessSpawnableEntities(spawnId, *spawnable);
        }
        else
        {
            AZ_Warning("UiGameEntityContext", false, "Spawnable asset '%s' failed to load.",
                it->second.m_asset.GetHint().c_str());
            FailSpawn(spawnId);
        }
    }

    // Stay connected only while something is still waiting to be completed
    bool anyFinished = false;
    for (const auto& [spawnId, pending] : m_pendingSpawns)
    {
        if (pending.m_state != PendingSpawn::State::Loading)
        {
            anyFinished = true;
            break;
        }
    }
    if (!anyFinished)
    {
        AZ::TickBus::Handler::BusDisconnect();
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::FailSpawn(UiSpawnId spawnId)
{
    m_pendingSpawns.erase(spawnId);
    UiGameEntityContextSpawnResultsBus::Event(spawnId, &UiGameEntityContextSpawnResultsBus::Events::OnEntityContextSpawnFailed);
    UiGameEntityContextNotificationBus::Broadcast(&UiGameEntityContextNotificationBus::Events::OnSpawnFailed, spawnId);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiGameEntityContext::ProcessSpawnableEntities(UiSpawnId spawnId, const AzFramework::Spawnable& spawnable)
{
    auto instantiatingIter = m_pendingSpawns.find(spawnId);
    if (instantiatingIter == m_pendingSpawns.end())
    {
        return;
    }

    // Take the spawn out of the map before sending any notification: handlers can start new spawns, which would
    // invalidate a reference into the map. The local copy also keeps the asset alive until we are done with it.
    const PendingSpawn pending = AZStd::move(instantiatingIter->second);
    m_pendingSpawns.erase(instantiatingIter);

    const auto& templateEntities = spawnable.GetEntities();
    if (templateEntities.empty())
    {
        AZ_Warning("UiGameEntityContext", false, "Spawnable '%s' contains no entities.", pending.m_asset.GetHint().c_str());
        FailSpawn(spawnId);
        return;
    }

    // Clone entities from the spawnable template with new entity IDs. They are cloned as one group so that
    // references between them (e.g. an element's child list) are remapped to the new ids regardless of order.
    AzFramework::EntityList templateEntityList;
    templateEntityList.reserve(templateEntities.size());
    for (const auto& templateEntity : templateEntities)
    {
        templateEntityList.push_back(templateEntity.get());
    }

    AzFramework::EntityList clonedEntities;
    clonedEntities.reserve(templateEntities.size());
    UiEntityCloneContainer::CloneEntities(templateEntityList, clonedEntities, m_serializeContext);

    if (clonedEntities.empty())
    {
        AZ_Warning("UiGameEntityContext", false, "Failed to clone entities from spawnable '%s'.", pending.m_asset.GetHint().c_str());
        FailSpawn(spawnId);
        return;
    }

    // Validate that all entities are valid UI entities
    if (!ValidateEntitiesAreValidForContext(clonedEntities))
    {
        AZ_Warning("UiGameEntityContext", false, "Spawnable '%s' contains entities that are not valid UI elements.",
            pending.m_asset.GetHint().c_str());
        for (AZ::Entity* entity : clonedEntities)
        {
            delete entity;
        }
        FailSpawn(spawnId);
        return;
    }

    // The entities exist but are not in the context or active yet (the same point at which LyShine sent
    // OnSlicePreInstantiate)
    UiGameEntityContextSpawnResultsBus::Event(spawnId, &UiGameEntityContextSpawnResultsBus::Events::OnEntityContextSpawnBegin);

    // Add entities to the entity context
    AddUiEntities(clonedEntities);

    // Create a set of all the top-level entities
    AZStd::unordered_set<AZ::Entity*> topLevelEntities;
    for (AZ::Entity* entity : clonedEntities)
    {
        topLevelEntities.insert(entity);
    }

    // Remove anything from the topLevelEntities set that is referenced as the child of another element
    for (AZ::Entity* entity : clonedEntities)
    {
        Shine::EntityArray children;
        UiElementBus::EventResult(children, entity->GetId(), &UiElementBus::Events::GetChildElements);

        for (auto child : children)
        {
            topLevelEntities.erase(child);
        }
    }

    AZ::Entity* parent = pending.m_parent;

    // Now topLevelElements contains all of the top-level elements in the set of newly cloned entities
    Shine::EntityArray entitiesToInit;
    for (auto entity : topLevelEntities)
    {
        entitiesToInit.push_back(entity);
    }

    // There must be at least one element
    AZ_Assert(entitiesToInit.size() >= 1, "There must be at least one top-level entity in a UI spawnable.");

    // Initialize the internal parent pointers and the canvas pointer in the elements
    UiCanvasBus::Event(m_canvasEntityId, &UiCanvasBus::Events::FixupCreatedEntities, entitiesToInit, true, parent);

    // Add all of the top-level entities as children of the parent
    for (auto entity : topLevelEntities)
    {
        UiCanvasBus::Event(m_canvasEntityId, &UiCanvasBus::Events::AddElement, entity, parent, nullptr);
    }

    // Position the instantiated entities
    if (pending.m_isViewportPosition)
    {
        const AZ::Vector2& desiredViewportPosition = pending.m_position;

        AZ::Entity* rootElement = entitiesToInit[0];

        // Transform pivot position to canvas space
        AZ::Vector2 pivotPos;
        UiTransformBus::EventResult(pivotPos, rootElement->GetId(), &UiTransformBus::Events::GetCanvasSpacePivotNoScaleRotate);

        // Transform destination position to canvas space
        AZ::Matrix4x4 transformFromViewport;
        UiTransformBus::Event(rootElement->GetId(), &UiTransformBus::Events::GetTransformFromViewport, transformFromViewport);
        AZ::Vector3 destPos3 = transformFromViewport * AZ::Vector3(desiredViewportPosition.GetX(), desiredViewportPosition.GetY(), 0.0f);
        AZ::Vector2 destPos(destPos3.GetX(), destPos3.GetY());

        AZ::Vector2 offsetDelta = destPos - pivotPos;

        // Adjust offsets on all top level elements
        for (auto entity : entitiesToInit)
        {
            UiTransform2dInterface::Offsets offsets;
            UiTransform2dBus::EventResult(offsets, entity->GetId(), &UiTransform2dBus::Events::GetOffsets);
            UiTransform2dBus::Event(entity->GetId(), &UiTransform2dBus::Events::SetOffsets, offsets + offsetDelta);
        }
    }
    else if (!pending.m_position.IsZero())
    {
        AZ::Entity* rootElement = entitiesToInit[0];
        UiTransformBus::Event(rootElement->GetId(), &UiTransformBus::Events::MoveLocalPositionBy, pending.m_position);
    }

    // Collect all spawned entity IDs
    AZStd::vector<AZ::EntityId> spawnedEntityIds;
    spawnedEntityIds.reserve(clonedEntities.size());
    for (AZ::Entity* entity : clonedEntities)
    {
        spawnedEntityIds.push_back(entity->GetId());
    }

    // Notify via per-spawn results bus (used by UiSpawnerComponent)
    UiGameEntityContextSpawnResultsBus::Event(
        spawnId, &UiGameEntityContextSpawnResultsBus::Events::OnEntityContextSpawnCompleted, spawnedEntityIds);

    // Notify via broadcast bus
    UiGameEntityContextNotificationBus::Broadcast(
        &UiGameEntityContextNotificationBus::Events::OnSpawnCompleted, spawnId, spawnedEntityIds);
}
