/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Pipeline/ShineBuilder/UiPrefabBuilderWorker.h>

#include <Editor/UiEditorEntityCompilation.h>

#include <AssetBuilderSDK/SerializationDependencies.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/IO/ByteContainerStream.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/Serialization/Utils.h>
#include <AzFramework/Spawnable/Spawnable.h>
#include <AzFramework/Spawnable/SpawnableAssetHandler.h>
#include <AzToolsFramework/Debug/TraceContext.h>
#include <AzToolsFramework/Prefab/Spawnable/EditorOnlyEntityHandler/UiEditorOnlyEntityHandler.h>
#include <LmbrCentral/Rendering/TextureAsset.h>
#include <Shine/UiPrefabFile.h>

namespace Shine
{
    [[maybe_unused]] static constexpr const char* s_uiPrefabBuilder = "UiPrefabBuilder";

    AZ::Uuid UiPrefabBuilderWorker::GetUUID()
    {
        return AZ::Uuid::CreateString("{D21B172C-7EA6-4242-938F-63D540DA9EE4}");
    }

    void UiPrefabBuilderWorker::ShutDown()
    {
        m_isShuttingDown = true;
    }

    void UiPrefabBuilderWorker::CreateJobs(const AssetBuilderSDK::CreateJobsRequest& request, AssetBuilderSDK::CreateJobsResponse& response) const
    {
        if (m_isShuttingDown)
        {
            response.m_result = AssetBuilderSDK::CreateJobsResultCode::ShuttingDown;
            return;
        }

        for (const AssetBuilderSDK::PlatformInfo& info : request.m_enabledPlatforms)
        {
            AssetBuilderSDK::JobDescriptor jobDescriptor;
            jobDescriptor.m_jobKey = "UI Prefab";
            jobDescriptor.SetPlatformIdentifier(info.m_identifier.c_str());
            response.m_createJobOutputs.push_back(jobDescriptor);
        }

        response.m_result = AssetBuilderSDK::CreateJobsResultCode::Success;
    }

    void UiPrefabBuilderWorker::ProcessJob(const AssetBuilderSDK::ProcessJobRequest& request, AssetBuilderSDK::ProcessJobResponse& response) const
    {
        if (m_isShuttingDown)
        {
            response.m_resultCode = AssetBuilderSDK::ProcessJobResult_Cancelled;
            return;
        }

        AZ_TraceContext("Source", request.m_fullPath.c_str());
        response.m_resultCode = AssetBuilderSDK::ProcessJobResult_Failed;

        AZ::SerializeContext* serializeContext = nullptr;
        AZ::ComponentApplicationBus::BroadcastResult(serializeContext, &AZ::ComponentApplicationBus::Events::GetSerializeContext);
        if (!serializeContext)
        {
            AZ_Error(s_uiPrefabBuilder, false, "No serialize context.");
            return;
        }

        auto loadResult = UiPrefabFile::LoadFromFile(request.m_fullPath.c_str(), serializeContext);
        if (!loadResult)
        {
            AZ_Error(s_uiPrefabBuilder, false, "Failed to load the UI prefab: %s", loadResult.GetError().c_str());
            return;
        }
        AZStd::vector<AZ::Entity*> editorEntities = loadResult.TakeValue();

        // Convert editor components to runtime components and drop editor-only entities, as the canvas builder does
        AzToolsFramework::Prefab::PrefabConversionUtils::UiEditorOnlyEntityHandler uiEditorOnlyEntityHandler;
        const AZ::PlatformTagSet platformTags = { AZ_CRC_CE("renderer") };
        auto compileResult = CompileEditorEntities(editorEntities, platformTags, *serializeContext, { &uiEditorOnlyEntityHandler });
        for (AZ::Entity* entity : editorEntities)
        {
            delete entity;
        }
        if (!compileResult)
        {
            AZ_Error(s_uiPrefabBuilder, false, "Failed to convert the UI prefab entities for runtime:\n%s", compileResult.GetError().c_str());
            return;
        }

        AZStd::vector<AZ::Entity*> runtimeEntities = compileResult.TakeValue();
        if (runtimeEntities.empty())
        {
            AZ_Error(s_uiPrefabBuilder, false, "The UI prefab has no runtime entities.");
            return;
        }

        // The product is named after the source, so 'Foo.uiprefab' builds 'Foo.spawnable' next to it in the cache.
        // UiSpawnerComponent looks references converted from LyShine slices up by that path.
        AZStd::string productFileName(AZ::IO::PathView(request.m_sourceFile).Stem().Native());
        productFileName += AzFramework::Spawnable::DotFileExtension;

        AzFramework::Spawnable spawnable;
        for (AZ::Entity* entity : runtimeEntities)
        {
            entity->InvalidateDependencies();
            spawnable.GetEntities().emplace_back(entity);
        }

        AZStd::vector<AssetBuilderSDK::ProductDependency> productDependencies;
        AssetBuilderSDK::ProductPathDependencySet productPathDependencies;
        auto gatherCallback = [](
            const AZ::SerializeContext& context,
            void* instancePointer,
            const AZ::SerializeContext::ClassData* classData,
            const AZ::SerializeContext::ClassElement* classElement,
            AssetBuilderSDK::UniqueDependencyList& productDependencySet,
            AssetBuilderSDK::ProductPathDependencySet& productPathDependencySet,
            bool enumerateChildren)
        {
            // A texture reference also needs the sprite file of the same name, as for canvases
            static const auto textureAssetType = azrtti_typeid<AzFramework::SimpleAssetReference<LmbrCentral::TextureAsset>>();
            if (classData->m_typeId == textureAssetType)
            {
                auto* asset = reinterpret_cast<AzFramework::SimpleAssetReference<LmbrCentral::TextureAsset>*>(instancePointer);
                AZ::IO::Path spritePath(asset->GetAssetPath());
                if (!spritePath.empty())
                {
                    spritePath.ReplaceExtension("sprite");
                    productPathDependencySet.emplace(spritePath.String(), AssetBuilderSDK::ProductPathDependencyType::ProductFile);
                }
            }

            return AssetBuilderSDK::UpdateDependenciesFromClassData(
                context, instancePointer, classData, classElement, productDependencySet, productPathDependencySet, enumerateChildren);
        };
        for (const auto& entity : spawnable.GetEntities())
        {
            AssetBuilderSDK::GatherProductDependencies(
                *serializeContext, entity.get(), productDependencies, productPathDependencies, gatherCallback);
        }

        AZ::IO::Path productPath(request.m_tempDirPath);
        productPath /= productFileName;

        AZStd::vector<AZ::u8> productData;
        AZ::IO::ByteContainerStream<AZStd::vector<AZ::u8>> productStream(&productData);
        if (!AZ::Utils::SaveObjectToStream(productStream, AZ::DataStream::ST_BINARY, &spawnable, serializeContext))
        {
            AZ_Error(s_uiPrefabBuilder, false, "Failed to serialize the spawnable.");
            return;
        }

        AZ::IO::SystemFile productFile;
        if (!productFile.Open(productPath.c_str(),
                AZ::IO::SystemFile::SF_OPEN_CREATE | AZ::IO::SystemFile::SF_OPEN_CREATE_PATH | AZ::IO::SystemFile::SF_OPEN_WRITE_ONLY) ||
            productFile.Write(productData.data(), productData.size()) != productData.size())
        {
            AZ_Error(s_uiPrefabBuilder, false, "Failed to write '%s'.", productPath.c_str());
            return;
        }
        productFile.Close();

        AssetBuilderSDK::JobProduct product(productPath.String(), azrtti_typeid<AzFramework::Spawnable>(),
            AzFramework::SpawnableAssetHandler::BuildSubId(productFileName));
        product.m_dependencies = AZStd::move(productDependencies);
        product.m_pathDependencies = AZStd::move(productPathDependencies);
        product.m_dependenciesHandled = true;
        response.m_outputProducts.push_back(AZStd::move(product));
        response.m_resultCode = AssetBuilderSDK::ProcessJobResult_Success;
    }
} // namespace Shine
