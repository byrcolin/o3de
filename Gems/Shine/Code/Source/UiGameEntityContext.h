/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <Shine/UiEntityContext.h>
#include <Shine/Bus/UiGameEntityContextBus.h>
#include "UiSimpleEntityOwnershipService.h"
#include <AzFramework/Spawnable/Spawnable.h>
#include <AzCore/Asset/AssetManager.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/TickBus.h>

////////////////////////////////////////////////////////////////////////////////////////////////////
//! The UiGameEntityContext is used for a canvas that is loaded in game as opposed to being
//! open for editing
class UiGameEntityContext
    : public UiEntityContext
    , public UiGameEntityContextBus::Handler
    , public AZ::Data::AssetBus::MultiHandler
    , public AZ::TickBus::Handler
{
public: // member functions

    UiGameEntityContext(AZ::EntityId canvasEntityId = AZ::EntityId());
    ~UiGameEntityContext() override;

    bool HandleLoadedEntities(const AZStd::vector<AZ::Entity*>& entities, bool remapIds,
        AZStd::unordered_map<AZ::EntityId, AZ::EntityId>* idRemapTable = nullptr);

    // EntityContext
    bool DestroyEntity(AZ::Entity* entity) override;
    // ~EntityContext

    // UiEntityContext
    void InitUiContext() override;
    void DestroyUiContext() override;
    bool SaveToStreamForGame(AZ::IO::GenericStream& stream, AZ::DataStream::StreamType streamType) override;
    bool SaveCanvasEntityToStreamForGame(AZ::Entity* canvasEntity, AZ::IO::GenericStream& stream, AZ::DataStream::StreamType streamType) override;
    // ~UiEntityContext

    // UiEntityContextRequestBus
    AZ::Entity* CreateUiEntity(const char* name) override;
    void AddUiEntity(AZ::Entity* entity) override;
    void AddUiEntities(const AzFramework::EntityList& entities) override;
    bool CloneUiEntities(const AZStd::vector<AZ::EntityId>& sourceEntities, AzFramework::EntityList& resultEntities) override;
    bool DestroyUiEntity(AZ::EntityId entityId) override;
    // ~UiEntityContextRequestBus

    // UiGameEntityContextBus
    UiSpawnId SpawnSpawnable(
        const AZ::Data::Asset<AzFramework::Spawnable>& spawnableAsset, const AZ::Vector2& position, bool isViewportPosition,
        AZ::Entity* parent) override;
    // ~UiGameEntityContextBus

    // AZ::Data::AssetBus::MultiHandler
    void OnAssetReady(AZ::Data::Asset<AZ::Data::AssetData> asset) override;
    void OnAssetError(AZ::Data::Asset<AZ::Data::AssetData> asset) override;
    // ~AZ::Data::AssetBus

    // AZ::TickBus::Handler
    void OnTick(float deltaTime, AZ::ScriptTimePoint time) override;
    // ~AZ::TickBus

    void SetCanvasEntity(AZ::EntityId canvasEntityId) { m_canvasEntityId = canvasEntityId; }

protected: // member functions

    void OnContextEntitiesAdded(const AzFramework::EntityList& entities) override;
    void InitializeEntities(const AzFramework::EntityList& entities);

    // Used to validate that entities being loaded are valid for this context
    bool ValidateEntitiesAreValidForContext(const AzFramework::EntityList& entities) override;

    // Mark every pending spawn of the given asset as finished loading (successfully or not)
    void OnSpawnableLoadFinished(const AZ::Data::AssetId& assetId, bool succeeded);

    // Complete every pending spawn whose asset has finished loading, in the order they were requested
    void ProcessFinishedSpawns();

    // Clone entities from a spawnable and integrate them into the UI context
    void ProcessSpawnableEntities(UiSpawnId spawnId, const AzFramework::Spawnable& spawnable);

    // Send the failure notifications for a spawn and forget it
    void FailSpawn(UiSpawnId spawnId);

protected: // data

    struct PendingSpawn
    {
        enum class State
        {
            Loading,    //!< Waiting for the spawnable asset to load
            Ready,      //!< The asset is loaded; the spawn completes on the next tick
            Failed      //!< The asset failed to load; the failure is reported on the next tick
        };

        PendingSpawn(const AZ::Data::Asset<AzFramework::Spawnable>& asset,
            const AZ::Vector2& position, bool isViewportPosition, AZ::Entity* parent)
            : m_asset(asset)
            , m_position(position)
            , m_isViewportPosition(isViewportPosition)
            , m_parent(parent) {}

        //! A loading reference to the asset. It keeps the asset alive until the spawn is done.
        AZ::Data::Asset<AzFramework::Spawnable> m_asset;
        AZ::Vector2                             m_position;
        bool                                    m_isViewportPosition;
        AZ::Entity*                             m_parent;
        State                                   m_state = State::Loading;
    };

    AZStd::unordered_map<UiSpawnId, PendingSpawn> m_pendingSpawns;
    UiSpawnId m_nextSpawnId = 1;

    AZ::EntityId m_canvasEntityId;
};
