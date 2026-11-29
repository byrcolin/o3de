/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Shine/UiPrefabFile.h>

#include "UiElementComponent.h"

#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/JSON/prettywriter.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/Serialization/Json/JsonSerialization.h>
#include <AzCore/Serialization/Json/RegistrationContext.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/std/containers/unordered_set.h>

namespace UiPrefabFile
{
    namespace
    {
        constexpr const char* EntitiesKey = "Entities";

        void ResolveContexts(AZ::SerializeContext*& serializeContext, AZ::JsonRegistrationContext*& registrationContext)
        {
            if (!serializeContext)
            {
                AZ::ComponentApplicationBus::BroadcastResult(serializeContext, &AZ::ComponentApplicationBus::Events::GetSerializeContext);
            }
            if (!registrationContext)
            {
                AZ::ComponentApplicationBus::BroadcastResult(
                    registrationContext, &AZ::ComponentApplicationBus::Events::GetJsonRegistrationContext);
            }
        }
    } // namespace

    AZ::Outcome<AZStd::string, AZStd::string> SaveToString(
        const AZStd::vector<AZ::Entity*>& entities,
        AZ::SerializeContext* serializeContext,
        AZ::JsonRegistrationContext* registrationContext)
    {
        ResolveContexts(serializeContext, registrationContext);
        if (!serializeContext || !registrationContext)
        {
            return AZ::Failure(AZStd::string("No serialize or JSON registration context."));
        }

        AZ::JsonSerializerSettings settings;
        settings.m_serializeContext = serializeContext;
        settings.m_registrationContext = registrationContext;

        rapidjson::Document document(rapidjson::kObjectType);
        auto& allocator = document.GetAllocator();
        rapidjson::Value entitiesValue(rapidjson::kObjectType);

        for (const AZ::Entity* entity : entities)
        {
            if (!entity)
            {
                continue;
            }

            rapidjson::Value entityValue(rapidjson::kObjectType);
            AZ::JsonSerializationResult::ResultCode result = AZ::JsonSerialization::Store(entityValue, allocator, *entity, settings);
            if (result.GetProcessing() == AZ::JsonSerializationResult::Processing::Halted)
            {
                return AZ::Failure(AZStd::string::format("Failed to store entity '%s' as JSON.", entity->GetName().c_str()));
            }

            // Same key format as the entities of a .prefab
            AZStd::string key = AZStd::string::format("Entity_[%llu]", static_cast<AZ::u64>(entity->GetId()));
            entitiesValue.AddMember(rapidjson::Value(key.c_str(), allocator), AZStd::move(entityValue), allocator);
        }

        document.AddMember(rapidjson::StringRef(EntitiesKey), AZStd::move(entitiesValue), allocator);

        rapidjson::StringBuffer buffer;
        rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
        writer.SetIndent(' ', 4);
        document.Accept(writer);

        AZStd::string json(buffer.GetString(), buffer.GetSize());
        json += '\n';
        return AZ::Success(AZStd::move(json));
    }

    AZ::Outcome<AZStd::vector<AZ::Entity*>, AZStd::string> LoadFromString(
        AZStd::string_view json,
        AZ::SerializeContext* serializeContext,
        AZ::JsonRegistrationContext* registrationContext)
    {
        ResolveContexts(serializeContext, registrationContext);
        if (!serializeContext || !registrationContext)
        {
            return AZ::Failure(AZStd::string("No serialize or JSON registration context."));
        }

        rapidjson::Document document;
        document.Parse(json.data(), json.size());
        if (document.HasParseError())
        {
            return AZ::Failure(AZStd::string::format("Not valid JSON (error at offset %zu).", document.GetErrorOffset()));
        }

        auto entitiesMember = document.IsObject() ? document.FindMember(EntitiesKey) : document.MemberEnd();
        if (entitiesMember == document.MemberEnd() || !entitiesMember->value.IsObject())
        {
            return AZ::Failure(AZStd::string::format("There is no \"%s\" object.", EntitiesKey));
        }

        AZ::JsonDeserializerSettings settings;
        settings.m_serializeContext = serializeContext;
        settings.m_registrationContext = registrationContext;

        AZStd::vector<AZ::Entity*> entities;
        for (auto& member : entitiesMember->value.GetObject())
        {
            auto entity = AZStd::make_unique<AZ::Entity>();
            AZ::JsonSerializationResult::ResultCode result = AZ::JsonSerialization::Load(*entity, member.value, settings);
            if (result.GetProcessing() == AZ::JsonSerializationResult::Processing::Halted)
            {
                for (AZ::Entity* loaded : entities)
                {
                    delete loaded;
                }
                return AZ::Failure(AZStd::string::format("Failed to load entity \"%s\".", member.name.GetString()));
            }
            entities.push_back(entity.release());
        }

        return AZ::Success(AZStd::move(entities));
    }

    AZ::Outcome<AZStd::vector<AZ::Entity*>, AZStd::string> LoadFromFile(
        const char* path,
        AZ::SerializeContext* serializeContext,
        AZ::JsonRegistrationContext* registrationContext)
    {
        AZ::IO::SystemFile file;
        if (!file.Open(path, AZ::IO::SystemFile::SF_OPEN_READ_ONLY))
        {
            return AZ::Failure(AZStd::string::format("Could not open '%s'.", path));
        }

        AZStd::string json;
        json.resize_no_construct(file.Length());
        const AZ::IO::SizeType bytesRead = file.Read(json.size(), json.data());
        file.Close();
        if (bytesRead != json.size())
        {
            return AZ::Failure(AZStd::string::format("Could not read '%s'.", path));
        }

        auto result = LoadFromString(json, serializeContext, registrationContext);
        if (!result)
        {
            return AZ::Failure(AZStd::string::format("'%s': %s", path, result.GetError().c_str()));
        }
        return result;
    }

    AZStd::vector<AZ::Entity*> FindTopLevelEntities(const AZStd::vector<AZ::Entity*>& entities)
    {
        AZStd::unordered_set<AZ::EntityId> childIds;
        for (AZ::Entity* entity : entities)
        {
            if (UiElementComponent* element = entity ? entity->FindComponent<UiElementComponent>() : nullptr)
            {
                const int numChildren = element->GetNumChildElements();
                for (int i = 0; i < numChildren; ++i)
                {
                    childIds.insert(element->GetChildEntityId(i));
                }
            }
        }

        AZStd::vector<AZ::Entity*> topLevel;
        for (AZ::Entity* entity : entities)
        {
            if (entity && !childIds.contains(entity->GetId()))
            {
                topLevel.push_back(entity);
            }
        }
        return topLevel;
    }
} // namespace UiPrefabFile
