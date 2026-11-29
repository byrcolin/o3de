/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AssetBuilderSDK/AssetBuilderBusses.h>
#include <AssetBuilderSDK/AssetBuilderSDK.h>
#include <AzCore/std/parallel/atomic.h>

namespace Shine
{
    //! Builds a .spawnable product from each .uiprefab, so that UiSpawnerComponent can spawn it at runtime.
    //! The spawnable holds the prefab's elements with editor components converted to runtime components. Unlike
    //! the spawnable of a .prefab it has no container entity: every entity in it is a UI element.
    class UiPrefabBuilderWorker
        : public AssetBuilderSDK::AssetBuilderCommandBus::Handler
    {
    public:
        static AZ::Uuid GetUUID();

        void CreateJobs(const AssetBuilderSDK::CreateJobsRequest& request, AssetBuilderSDK::CreateJobsResponse& response) const;
        void ProcessJob(const AssetBuilderSDK::ProcessJobRequest& request, AssetBuilderSDK::ProcessJobResponse& response) const;

        // AssetBuilderSDK::AssetBuilderCommandBus
        void ShutDown() override;

    private:
        AZStd::atomic_bool m_isShuttingDown = false;
    };
} // namespace Shine
