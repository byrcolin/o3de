/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include "ShineTest.h"

#include "UiCanvasComponent.h"
#include "UiElementComponent.h"
#include "UiGameEntityContext.h"
#include "UiSpawnerComponent.h"
#include "UiTransform2dComponent.h"

#include <AzCore/Asset/AssetManagerComponent.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TickBus.h>
#include <AzCore/IO/Streamer/StreamerComponent.h>
#include <AzCore/Jobs/JobManagerComponent.h>
#include <AzCore/Slice/SliceSystemComponent.h>
#include <AzCore/Task/TaskGraphSystemComponent.h>
#include <AzFramework/Application/Application.h>
#include <AzFramework/Asset/AssetSystemComponent.h>
#include <AzFramework/Entity/GameEntityContextComponent.h>
#include <AzFramework/Spawnable/Spawnable.h>
#include <AzFramework/Spawnable/SpawnableAssetHandler.h>
#include <Shine/Bus/UiSpawnerBus.h>

namespace UnitTest
{
    class UiSpawnerTestApplication
        : public AzFramework::Application
    {
        void Reflect(AZ::ReflectContext* context) override
        {
            AzFramework::Application::Reflect(context);
            UiSerialize::ReflectUiTypes(context); //< needed to clone UI entities and to serialize anchors and offsets
        }

        AZ::ComponentTypeList GetRequiredSystemComponents() const override
        {
            return AZ::ComponentTypeList{
                azrtti_typeid<AZ::AssetManagerComponent>(),
                azrtti_typeid<AZ::JobManagerComponent>(),
                azrtti_typeid<AZ::TaskGraphSystemComponent>(),
                azrtti_typeid<AZ::StreamerComponent>(),
                azrtti_typeid<AZ::SliceSystemComponent>(),
                azrtti_typeid<AzFramework::GameEntityContextComponent>(),
                azrtti_typeid<AzFramework::AssetSystem::AssetSystemComponent>(),
            };
        }

        void RegisterCoreComponents() override
        {
            AzFramework::Application::RegisterCoreComponents();
            RegisterComponentDescriptor(UiTransform2dComponent::CreateDescriptor());
            RegisterComponentDescriptor(UiElementComponent::CreateDescriptor());
            RegisterComponentDescriptor(UiSpawnerComponent::CreateDescriptor());
            RegisterComponentDescriptor(UiCanvasComponent::CreateDescriptor());
        }
    };

    //! Records the notifications a spawner sends, in order
    class SpawnerListener
        : public UiSpawnerNotificationBus::Handler
    {
    public:
        struct Event
        {
            AZStd::string m_name;
            AzFramework::EntitySpawnTicket::Id m_ticket;
        };

        explicit SpawnerListener(AZ::EntityId spawner) { UiSpawnerNotificationBus::Handler::BusConnect(spawner); }
        ~SpawnerListener() override { UiSpawnerNotificationBus::Handler::BusDisconnect(); }

        void OnSpawnBegin(const AzFramework::EntitySpawnTicket::Id& ticket) override { m_events.push_back({ "Begin", ticket }); }
        void OnEntitySpawned(const AzFramework::EntitySpawnTicket::Id& ticket, const AZ::EntityId&) override { m_events.push_back({ "Entity", ticket }); }
        void OnEntitiesSpawned(const AzFramework::EntitySpawnTicket::Id& ticket, const AZStd::vector<AZ::EntityId>&) override { m_events.push_back({ "Entities", ticket }); }
        void OnTopLevelEntitiesSpawned(const AzFramework::EntitySpawnTicket::Id& ticket, const AZStd::vector<AZ::EntityId>& ids) override
        {
            m_events.push_back({ "TopLevel", ticket });
            m_topLevel.insert(m_topLevel.end(), ids.begin(), ids.end());
        }
        void OnSpawnEnd(const AzFramework::EntitySpawnTicket::Id& ticket) override { m_events.push_back({ "End", ticket }); }
        void OnSpawnFailed(const AzFramework::EntitySpawnTicket::Id& ticket) override { m_events.push_back({ "Failed", ticket }); }

        AZStd::vector<AzFramework::EntitySpawnTicket::Id> TicketsFor(const char* name) const
        {
            AZStd::vector<AzFramework::EntitySpawnTicket::Id> tickets;
            for (const Event& e : m_events)
            {
                if (e.m_name == name)
                {
                    tickets.push_back(e.m_ticket);
                }
            }
            return tickets;
        }

        AZStd::vector<Event> m_events;
        AZStd::vector<AZ::EntityId> m_topLevel;
    };

    class UiSpawnerComponentTest
        : public UnitTest::LeakDetectionFixture
    {
    protected:
        void SetUp() override
        {
            AZ::ComponentApplication::Descriptor appDescriptor;
            appDescriptor.m_useExistingAllocator = true;

            m_application = aznew UiSpawnerTestApplication();
            AZ::ComponentApplication::StartupParameters startupParameters;
            startupParameters.m_loadSettingsRegistry = false;
            m_application->Start(appDescriptor, startupParameters);

            // The spawnables these tests create in memory are released through the spawnable asset handler
            m_spawnableHandler = aznew AzFramework::SpawnableAssetHandler();
            AZ::Data::AssetManager::Instance().RegisterHandler(m_spawnableHandler, azrtti_typeid<AzFramework::Spawnable>());

            m_entityContext = new UiGameEntityContext(); //< the canvas takes ownership
            m_canvas = UiCanvasComponent::CreateCanvasInternal(m_entityContext, false);
            m_entityContext->SetCanvasEntity(m_canvas->GetEntityId());
        }

        void TearDown() override
        {
            delete m_canvas->GetEntity();
            m_canvas = nullptr;
            m_entityContext = nullptr;

            AZ::TickBus::ExecuteQueuedEvents();
            AZ::Data::AssetManager::Instance().DispatchEvents();
            AZ::Data::AssetManager::Instance().UnregisterHandler(m_spawnableHandler);
            delete m_spawnableHandler;
            m_spawnableHandler = nullptr;

            m_application->Stop();
            delete m_application;
            m_application = nullptr;
        }

        AZ::Entity* CreateSpawner(const char* name)
        {
            AZ::Entity* spawner = m_canvas->CreateChildElement(name);
            spawner->Deactivate();
            spawner->CreateComponent<UiTransform2dComponent>();
            spawner->CreateComponent<UiSpawnerComponent>();
            spawner->Activate();
            return spawner;
        }

        //! A spawnable holding one UI element with one child
        static AZ::Data::Asset<AzFramework::Spawnable> CreateSpawnable(AZ::Data::AssetData::AssetStatus status, bool withEntities = true)
        {
            auto* spawnable = aznew AzFramework::Spawnable(AZ::Data::AssetId(AZ::Uuid::CreateRandom(), 0), status);
            if (withEntities)
            {
                auto parent = AZStd::make_unique<AZ::Entity>("SpawnedParent");
                auto child = AZStd::make_unique<AZ::Entity>("SpawnedChild");
                UiElementComponent* parentElement = parent->CreateComponent<UiElementComponent>();
                parent->CreateComponent<UiTransform2dComponent>();
                child->CreateComponent<UiElementComponent>();
                child->CreateComponent<UiTransform2dComponent>();
                parentElement->AddChild(child.get());

                spawnable->GetEntities().push_back(AZStd::move(parent));
                spawnable->GetEntities().push_back(AZStd::move(child));
            }
            return AZ::Data::Asset<AzFramework::Spawnable>(spawnable, AZ::Data::AssetLoadBehavior::Default);
        }

        static void Tick()
        {
            AZ::TickBus::ExecuteQueuedEvents();
            AZ::TickBus::Broadcast(&AZ::TickEvents::OnTick, 0.0f, AZ::ScriptTimePoint());
        }

        AzFramework::EntitySpawnTicket::Id Spawn(AZ::EntityId spawner, const AZ::Data::Asset<AzFramework::Spawnable>& spawnable)
        {
            AzFramework::EntitySpawnTicket::Id ticket = 0;
            UiSpawnerBus::EventResult(ticket, spawner, &UiSpawnerBus::Events::SpawnSpawnable, spawnable);
            return ticket;
        }

        UiSpawnerTestApplication* m_application = nullptr;
        UiGameEntityContext* m_entityContext = nullptr;
        UiCanvasComponent* m_canvas = nullptr;
        AzFramework::SpawnableAssetHandler* m_spawnableHandler = nullptr;
    };

    // A spawn of an already loaded spawnable must not notify inside the Spawn call: the caller only gets the
    // ticket when the call returns.
    TEST_F(UiSpawnerComponentTest, UiSpawnerComponent_LoadedSpawnable_NotifiesOnNextTick)
    {
        AZ::Entity* spawner = CreateSpawner("Spawner");
        SpawnerListener listener(spawner->GetId());
        auto spawnable = CreateSpawnable(AZ::Data::AssetData::AssetStatus::Ready);

        const AzFramework::EntitySpawnTicket::Id ticket = Spawn(spawner->GetId(), spawnable);
        EXPECT_NE(ticket, 0u);
        EXPECT_TRUE(listener.m_events.empty());

        Tick();

        ASSERT_EQ(listener.m_events.size(), 6); // Begin, 2 x Entity, Entities, TopLevel, End
        EXPECT_EQ(listener.m_events.front().m_name, "Begin");
        EXPECT_EQ(listener.m_events.back().m_name, "End");
        for (const auto& e : listener.m_events)
        {
            EXPECT_EQ(e.m_ticket, ticket);
        }

        // The spawned top-level element is a child of the spawner, with its own child below it
        ASSERT_EQ(listener.m_topLevel.size(), 1);
        AZ::EntityId parentOfSpawned;
        UiElementBus::EventResult(parentOfSpawned, listener.m_topLevel[0], &UiElementBus::Events::GetParentEntityId);
        EXPECT_EQ(parentOfSpawned, spawner->GetId());
        int childCount = 0;
        UiElementBus::EventResult(childCount, listener.m_topLevel[0], &UiElementBus::Events::GetNumChildElements);
        EXPECT_EQ(childCount, 1);

        // Nothing more arrives on later ticks
        Tick();
        EXPECT_EQ(listener.m_events.size(), 6);
    }

    // Several spawns of one asset that is still loading must all complete when it is ready, in request order
    TEST_F(UiSpawnerComponentTest, UiSpawnerComponent_SeveralSpawnsOfLoadingSpawnable_AllComplete)
    {
        AZ::Entity* spawner = CreateSpawner("Spawner");
        SpawnerListener listener(spawner->GetId());
        auto spawnable = CreateSpawnable(AZ::Data::AssetData::AssetStatus::Loading);

        const AzFramework::EntitySpawnTicket::Id ticket1 = Spawn(spawner->GetId(), spawnable);
        const AzFramework::EntitySpawnTicket::Id ticket2 = Spawn(spawner->GetId(), spawnable);
        const AzFramework::EntitySpawnTicket::Id ticket3 = Spawn(spawner->GetId(), spawnable);
        EXPECT_NE(ticket1, ticket2);
        EXPECT_NE(ticket2, ticket3);

        Tick();
        EXPECT_TRUE(listener.m_events.empty()); // still loading

        AZ::Data::AssetBus::Event(spawnable.GetId(), &AZ::Data::AssetBus::Events::OnAssetReady, spawnable);
        EXPECT_TRUE(listener.m_events.empty()); // results come on the tick, not inside OnAssetReady

        Tick();
        const AZStd::vector<AzFramework::EntitySpawnTicket::Id> expected{ ticket1, ticket2, ticket3 };
        EXPECT_EQ(listener.TicketsFor("End"), expected);
        EXPECT_TRUE(listener.TicketsFor("Failed").empty());
        EXPECT_EQ(listener.m_topLevel.size(), 3);
    }

    // A load error fails every spawn that was waiting on the asset
    TEST_F(UiSpawnerComponentTest, UiSpawnerComponent_SpawnableLoadError_AllSpawnsFail)
    {
        AZ::Entity* spawner = CreateSpawner("Spawner");
        SpawnerListener listener(spawner->GetId());
        auto spawnable = CreateSpawnable(AZ::Data::AssetData::AssetStatus::Loading);

        const AzFramework::EntitySpawnTicket::Id ticket1 = Spawn(spawner->GetId(), spawnable);
        const AzFramework::EntitySpawnTicket::Id ticket2 = Spawn(spawner->GetId(), spawnable);

        AZ_TEST_START_TRACE_SUPPRESSION;
        AZ::Data::AssetBus::Event(spawnable.GetId(), &AZ::Data::AssetBus::Events::OnAssetError, spawnable);
        Tick();
        AZ_TEST_STOP_TRACE_SUPPRESSION_NO_COUNT;

        const AZStd::vector<AzFramework::EntitySpawnTicket::Id> expected{ ticket1, ticket2 };
        EXPECT_EQ(listener.TicketsFor("Failed"), expected);
        EXPECT_TRUE(listener.TicketsFor("Begin").empty());
    }

    // An empty spawnable is reported as a failure instead of leaving the spawn pending forever
    TEST_F(UiSpawnerComponentTest, UiSpawnerComponent_EmptySpawnable_Fails)
    {
        AZ::Entity* spawner = CreateSpawner("Spawner");
        SpawnerListener listener(spawner->GetId());
        auto spawnable = CreateSpawnable(AZ::Data::AssetData::AssetStatus::Ready, false);

        const AzFramework::EntitySpawnTicket::Id ticket = Spawn(spawner->GetId(), spawnable);

        AZ_TEST_START_TRACE_SUPPRESSION;
        Tick();
        AZ_TEST_STOP_TRACE_SUPPRESSION_NO_COUNT;

        const AZStd::vector<AzFramework::EntitySpawnTicket::Id> expected{ ticket };
        EXPECT_EQ(listener.TicketsFor("Failed"), expected);
    }

    // A spawner with nothing assigned still returns a ticket and reports the failure on the next tick
    TEST_F(UiSpawnerComponentTest, UiSpawnerComponent_NoSpawnableAssigned_FailsOnNextTick)
    {
        AZ::Entity* spawner = CreateSpawner("Spawner");
        SpawnerListener listener(spawner->GetId());

        AzFramework::EntitySpawnTicket::Id ticket = 0;
        AZ_TEST_START_TRACE_SUPPRESSION;
        UiSpawnerBus::EventResult(ticket, spawner->GetId(), &UiSpawnerBus::Events::Spawn);
        AZ_TEST_STOP_TRACE_SUPPRESSION_NO_COUNT;

        EXPECT_NE(ticket, 0u);
        EXPECT_TRUE(listener.m_events.empty());

        Tick();
        const AZStd::vector<AzFramework::EntitySpawnTicket::Id> expected{ ticket };
        EXPECT_EQ(listener.TicketsFor("Failed"), expected);
    }

    // Ticket ids don't repeat across spawners, so one handler can listen to several spawners
    TEST_F(UiSpawnerComponentTest, UiSpawnerComponent_TicketsAreUniqueAcrossSpawners)
    {
        AZ::Entity* spawnerA = CreateSpawner("SpawnerA");
        AZ::Entity* spawnerB = CreateSpawner("SpawnerB");
        auto spawnable = CreateSpawnable(AZ::Data::AssetData::AssetStatus::Ready);

        const AzFramework::EntitySpawnTicket::Id ticketA = Spawn(spawnerA->GetId(), spawnable);
        const AzFramework::EntitySpawnTicket::Id ticketB = Spawn(spawnerB->GetId(), spawnable);
        EXPECT_NE(ticketA, ticketB);

        Tick();
    }
} // namespace UnitTest
