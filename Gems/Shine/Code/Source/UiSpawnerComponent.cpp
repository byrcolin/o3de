/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#include "UiSpawnerComponent.h"

#include <AzCore/Asset/AssetSerializer.h>
#include <AzCore/Serialization/EditContext.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/RTTI/BehaviorContext.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/TickBus.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/std/parallel/atomic.h>

#include <Shine/Bus/UiGameEntityContextBus.h>
#include <Shine/Bus/UiElementBus.h>
#include <AzFramework/Translation/TranslationDef.h>

// BehaviorContext UiSpawnerNotificationBus forwarder
class BehaviorUiSpawnerNotificationBusHandler
    : public UiSpawnerNotificationBus::Handler
    , public AZ::BehaviorEBusHandler
{
public:
    AZ_EBUS_BEHAVIOR_BINDER(BehaviorUiSpawnerNotificationBusHandler, "{95213AF9-F8F4-4D86-8C68-625F5AFE78FA}", AZ::SystemAllocator,
        OnSpawnBegin, OnEntitySpawned, OnEntitiesSpawned, OnTopLevelEntitiesSpawned, OnSpawnEnd, OnSpawnFailed);

    void OnSpawnBegin(const AzFramework::EntitySpawnTicket::Id& ticketId) override
    {
        Call(FN_OnSpawnBegin, ticketId);
    }

    void OnEntitySpawned(const AzFramework::EntitySpawnTicket::Id& ticketId, const AZ::EntityId& id) override
    {
        Call(FN_OnEntitySpawned, ticketId, id);
    }

    void OnEntitiesSpawned(const AzFramework::EntitySpawnTicket::Id& ticketId, const AZStd::vector<AZ::EntityId>& spawnedEntities) override
    {
        Call(FN_OnEntitiesSpawned, ticketId, spawnedEntities);
    }

    void OnTopLevelEntitiesSpawned(const AzFramework::EntitySpawnTicket::Id& ticketId, const AZStd::vector<AZ::EntityId>& spawnedEntities) override
    {
        Call(FN_OnTopLevelEntitiesSpawned, ticketId, spawnedEntities);
    }

    void OnSpawnEnd(const AzFramework::EntitySpawnTicket::Id& ticketId) override
    {
        Call(FN_OnSpawnEnd, ticketId);
    }

    void OnSpawnFailed(const AzFramework::EntitySpawnTicket::Id& ticketId) override
    {
        Call(FN_OnSpawnFailed, ticketId);
    }
};

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::Reflect(AZ::ReflectContext* context)
{
    AZ::SerializeContext* serializeContext = azrtti_cast<AZ::SerializeContext*>(context);
    if (serializeContext)
    {
        serializeContext->Class<UiSpawnerComponent, AZ::Component>()
            ->Version(2, &VersionConverter)
            ->Field("SpawnableAsset", &UiSpawnerComponent::m_spawnableAsset)
            ->Field("SpawnOnActivate", &UiSpawnerComponent::m_spawnOnActivate);

        AZ::EditContext* editContext = serializeContext->GetEditContext();
        if (editContext)
        {
            auto editInfo = editContext->Class<UiSpawnerComponent>(QT_TRANSLATE_NOOP("Shine", "UiSpawner"),
                    QT_TRANSLATE_NOOP("Shine", "The spawner component provides dynamic UI spawnable spawning support."));

            editInfo->ClassElement(AZ::Edit::ClassElements::EditorData, "")
                ->Attribute(AZ::Edit::Attributes::Category, "UI/Gameplay")
                ->Attribute(AZ::Edit::Attributes::Icon, "Icons/Components/Spawner.svg")
                ->Attribute(AZ::Edit::Attributes::ViewportIcon, "Icons/Components/Viewport/Spawner.svg")
                ->Attribute(AZ::Edit::Attributes::AppearsInAddComponentMenu, AZ_CRC_CE("UI"))
                ->Attribute(AZ::Edit::Attributes::AutoExpand, true);

            editInfo->DataElement(nullptr, &UiSpawnerComponent::m_spawnableAsset, QT_TRANSLATE_NOOP("Shine", "Spawnable"), QT_TRANSLATE_NOOP("Shine", "The spawnable to spawn"));
            editInfo->DataElement(nullptr, &UiSpawnerComponent::m_spawnOnActivate, QT_TRANSLATE_NOOP("Shine", "Spawn on activate"),
                QT_TRANSLATE_NOOP("Shine", "Should the component spawn the selected spawnable upon activation?"));
        }
    }

    AZ::BehaviorContext* behaviorContext = azrtti_cast<AZ::BehaviorContext*>(context);
    if (behaviorContext)
    {
        behaviorContext->EBus<UiSpawnerBus>("UiSpawnerBus")
            ->Event("Spawn", &UiSpawnerBus::Events::Spawn)
            ->Event("SpawnRelative", &UiSpawnerBus::Events::SpawnRelative)
            ->Event("SpawnAbsolute", &UiSpawnerBus::Events::SpawnViewport)
        ;

        behaviorContext->EBus<UiSpawnerNotificationBus>("UiSpawnerNotificationBus")
            ->Handler<BehaviorUiSpawnerNotificationBusHandler>()
        ;
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided)
{
    provided.push_back(AZ_CRC_CE("SpawnerService"));
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::GetDependentServices(AZ::ComponentDescriptor::DependencyArrayType& dependent)
{
    dependent.push_back(AZ_CRC_CE("TransformService"));
}

////////////////////////////////////////////////////////////////////////////////////////////////////
UiSpawnerComponent::UiSpawnerComponent() = default;

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::Activate()
{
    UiSpawnerBus::Handler::BusConnect(GetEntityId());

    if (m_spawnOnActivate)
    {
        SpawnSpawnableInternal(m_spawnableAsset, AZ::Vector2(0.0f, 0.0f), false);
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::Deactivate()
{
    UiSpawnerBus::Handler::BusDisconnect();
    UiGameEntityContextSpawnResultsBus::MultiHandler::BusDisconnect();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::Spawn()
{
    return SpawnSpawnableInternal(m_spawnableAsset, AZ::Vector2(0.0f, 0.0f), false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::SpawnRelative(const AZ::Vector2& relative)
{
    return SpawnSpawnableInternal(m_spawnableAsset, relative, false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::SpawnViewport(const AZ::Vector2& pos)
{
    return SpawnSpawnableInternal(m_spawnableAsset, pos, true);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::SpawnSpawnable(const AZ::Data::Asset<AzFramework::Spawnable>& spawnable)
{
    return SpawnSpawnableInternal(spawnable, AZ::Vector2(0.0f, 0.0f), false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::SpawnSpawnableRelative(const AZ::Data::Asset<AzFramework::Spawnable>& spawnable, const AZ::Vector2& relative)
{
    return SpawnSpawnableInternal(spawnable, relative, false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::SpawnSpawnableViewport(const AZ::Data::Asset<AzFramework::Spawnable>& spawnable, const AZ::Vector2& pos)
{
    return SpawnSpawnableInternal(spawnable, pos, true);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::OnEntityContextSpawnBegin()
{
    const UiSpawnId spawnId = (*UiGameEntityContextSpawnResultsBus::GetCurrentBusId());

    auto it = m_activeSpawns.find(spawnId);
    if (it != m_activeSpawns.end())
    {
        UiSpawnerNotificationBus::Event(GetEntityId(), &UiSpawnerNotificationBus::Events::OnSpawnBegin, it->second);
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::OnEntityContextSpawnCompleted(const AZStd::vector<AZ::EntityId>& spawnedEntities)
{
    const UiSpawnId spawnId = (*UiGameEntityContextSpawnResultsBus::GetCurrentBusId());

    // Find the ticket ID for this spawn
    auto it = m_activeSpawns.find(spawnId);
    if (it == m_activeSpawns.end())
    {
        return;
    }

    AzFramework::EntitySpawnTicket::Id ticketId = it->second;

    // Stop listening for this spawn (since it's done). We can have multiple spawns in flight.
    UiGameEntityContextSpawnResultsBus::MultiHandler::BusDisconnect(spawnId);
    m_activeSpawns.erase(it);

    // Notify per-entity
    for (const AZ::EntityId& entityId : spawnedEntities)
    {
        UiSpawnerNotificationBus::Event(GetEntityId(), &UiSpawnerNotificationBus::Events::OnEntitySpawned, ticketId, entityId);
    }

    // Notify all entities at once
    UiSpawnerNotificationBus::Event(GetEntityId(), &UiSpawnerNotificationBus::Events::OnEntitiesSpawned, ticketId, spawnedEntities);

    // Notify top-level entities
    AZStd::vector<AZ::EntityId> topLevelEntityIds = GetTopLevelEntities(spawnedEntities);
    UiSpawnerNotificationBus::Event(GetEntityId(), &UiSpawnerNotificationBus::Events::OnTopLevelEntitiesSpawned, ticketId, topLevelEntityIds);

    // Notify spawn end
    UiSpawnerNotificationBus::Event(GetEntityId(), &UiSpawnerNotificationBus::Events::OnSpawnEnd, ticketId);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiSpawnerComponent::OnEntityContextSpawnFailed()
{
    const UiSpawnId spawnId = (*UiGameEntityContextSpawnResultsBus::GetCurrentBusId());

    auto it = m_activeSpawns.find(spawnId);
    if (it == m_activeSpawns.end())
    {
        return;
    }

    AzFramework::EntitySpawnTicket::Id ticketId = it->second;

    UiGameEntityContextSpawnResultsBus::MultiHandler::BusDisconnect(spawnId);
    m_activeSpawns.erase(it);

    UiSpawnerNotificationBus::Event(GetEntityId(), &UiSpawnerNotificationBus::Events::OnSpawnFailed, ticketId);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AzFramework::EntitySpawnTicket::Id UiSpawnerComponent::SpawnSpawnableInternal(const AZ::Data::Asset<AzFramework::Spawnable>& spawnable, const AZ::Vector2& position, bool isViewportPosition)
{
    // Ticket ids are unique across all spawners in the process, so one handler can track tickets from several
    // spawners. They are never 0.
    static AZStd::atomic<AzFramework::EntitySpawnTicket::Id> s_nextTicketId{ 1 };
    AzFramework::EntitySpawnTicket::Id ticketId = s_nextTicketId++;
    if (ticketId == 0)
    {
        ticketId = s_nextTicketId++;
    }

    AZ::Data::Asset<AzFramework::Spawnable> spawnableToUse = ResolveSpawnable(spawnable);

    AzFramework::EntityContextId contextId = AzFramework::EntityContextId::CreateNull();
    AzFramework::EntityIdContextQueryBus::EventResult(
        contextId, GetEntityId(), &AzFramework::EntityIdContextQueryBus::Events::GetOwningContextId);

    UiSpawnId spawnId = InvalidUiSpawnId;
    if (spawnableToUse.GetId().IsValid())
    {
        UiGameEntityContextBus::EventResult(
            spawnId,
            contextId,
            &UiGameEntityContextBus::Events::SpawnSpawnable,
            spawnableToUse,
            position,
            isViewportPosition,
            GetEntity());
    }

    if (spawnId != InvalidUiSpawnId)
    {
        m_activeSpawns[spawnId] = ticketId;
        UiGameEntityContextSpawnResultsBus::MultiHandler::BusConnect(spawnId);
        return ticketId;
    }

    // Nothing to spawn (no spawnable assigned, or the spawner is not in a game canvas). Report the failure on the
    // next tick, like any other spawn result, so that the caller has the ticket id before the notification arrives.
    AZ_Warning("UiSpawnerComponent", false, "UiSpawner on entity '%s' has nothing to spawn%s%s.",
        GetEntity() ? GetEntity()->GetName().c_str() : "",
        spawnable.GetHint().empty() ? "" : ": could not find spawnable ",
        spawnable.GetHint().c_str());

    AZ::EntityId entityId = GetEntityId();
    AZ::TickBus::QueueFunction(
        [entityId, ticketId]()
        {
            UiSpawnerNotificationBus::Event(entityId, &UiSpawnerNotificationBus::Events::OnSpawnFailed, ticketId);
        });

    return ticketId;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AZ::Data::Asset<AzFramework::Spawnable> UiSpawnerComponent::ResolveSpawnable(const AZ::Data::Asset<AzFramework::Spawnable>& spawnable)
{
    if (spawnable.GetId().IsValid() || spawnable.GetHint().empty())
    {
        return spawnable;
    }

    // A reference with a path but no id, e.g. one converted from a LyShine dynamic slice reference (see
    // VersionConverter). Look the spawnable up by its product path.
    AZ::Data::AssetId assetId;
    AZ::Data::AssetCatalogRequestBus::BroadcastResult(
        assetId, &AZ::Data::AssetCatalogRequestBus::Events::GetAssetIdByPath, spawnable.GetHint().c_str(),
        azrtti_typeid<AzFramework::Spawnable>(), false);

    if (!assetId.IsValid())
    {
        return spawnable;
    }

    AZ::Data::Asset<AzFramework::Spawnable> resolved(assetId, azrtti_typeid<AzFramework::Spawnable>(), spawnable.GetHint());
    resolved.SetAutoLoadBehavior(AZ::Data::AssetLoadBehavior::NoLoad);
    return resolved;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool UiSpawnerComponent::VersionConverter(AZ::SerializeContext& context, AZ::SerializeContext::DataElementNode& classElement)
{
    // Version 1 (LyShine) referenced a dynamic slice in the "Slice" field. Version 2 references a spawnable.
    // LYShineToShine converts a UI slice to a .uiprefab at the same path, and a .uiprefab builds a spawnable named
    // after it. So keep the path, pointed at that spawnable, and let ResolveSpawnable look it up at runtime. The
    // asset id can't be known here; reassigning the spawnable in the UI Editor stores it.
    if (classElement.GetVersion() < 2)
    {
        AZStd::string sliceHint;
        if (AZ::SerializeContext::DataElementNode* sliceNode = classElement.FindSubElement(AZ_CRC_CE("Slice")))
        {
            const AZ::SerializeContext::DataElement& data = sliceNode->GetRawDataElement();
            if (data.m_dataType == AZ::SerializeContext::DataElement::DT_TEXT)
            {
                // Text form written by AssetSerializer: id={...}:0,type={...},hint={path},loadBehavior=N
                AZStd::string_view text(data.m_buffer.data(), data.m_dataSize);
                size_t hintStart = text.find("hint={");
                if (hintStart != AZStd::string_view::npos)
                {
                    hintStart += 6;
                    size_t hintEnd = text.find('}', hintStart);
                    if (hintEnd != AZStd::string_view::npos)
                    {
                        sliceHint = text.substr(hintStart, hintEnd - hintStart);
                    }
                }
            }
            classElement.RemoveElementByName(AZ_CRC_CE("Slice"));
        }

        AZ::Data::Asset<AzFramework::Spawnable> spawnableAsset;
        spawnableAsset.SetAutoLoadBehavior(AZ::Data::AssetLoadBehavior::NoLoad);
        if (!sliceHint.empty())
        {
            AZ::IO::Path spawnablePath(sliceHint);
            spawnablePath.ReplaceExtension("spawnable");
            spawnableAsset.SetHint(spawnablePath.String());

            AZ_Warning("UiSpawnerComponent", false,
                "Converted a UiSpawner reference to dynamic slice '%s' into a reference to spawnable '%s'. It is looked up "
                "by path at runtime; reassign the spawnable in the UI Editor to store its asset id.",
                sliceHint.c_str(), spawnablePath.c_str());
        }

        if (classElement.AddElementWithData(context, "SpawnableAsset", spawnableAsset) == -1)
        {
            return false;
        }
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AZStd::vector<AZ::EntityId> UiSpawnerComponent::GetTopLevelEntities(const AZStd::vector<AZ::EntityId>& entityIds)
{
    // Create a set of all the entities
    AZStd::unordered_set<AZ::EntityId> topLevelEntities;
    for (const AZ::EntityId& entityId : entityIds)
    {
        topLevelEntities.insert(entityId);
    }

    // Remove anything from the set that is referenced as the child of another element in the list
    for (const AZ::EntityId& entityId : entityIds)
    {
        Shine::EntityArray children;
        UiElementBus::EventResult(children, entityId, &UiElementBus::Events::GetChildElements);

        for (auto child : children)
        {
            topLevelEntities.erase(child->GetId());
        }
    }

    // Now topLevelElements contains all of the top-level elements in the set of newly instantiated entities
    // Copy the topLevelEntities set into a list
    AZStd::vector<AZ::EntityId> result;
    result.reserve(topLevelEntities.size());
    for (const AZ::EntityId& entityId : topLevelEntities)
    {
        result.push_back(entityId);
    }

    return result;
}
