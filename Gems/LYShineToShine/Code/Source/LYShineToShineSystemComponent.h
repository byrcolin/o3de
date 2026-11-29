/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <AzCore/Component/Component.h>
#include <AzCore/Console/IConsole.h>
#include <AzFramework/API/ApplicationAPI.h>

namespace LYShineToShine
{
    //! System component of the gem that provides the "convert_slices" and "upgrade_canvases" console commands,
    //! which convert LyShine UI slices to .uiprefab and LyShine canvases (format 1-2) to the Shine format 4.
    class LYShineToShineSystemComponent
        : public AZ::Component
    {
    public:
        AZ_COMPONENT(LYShineToShineSystemComponent, "{E30ECCCD-B1CD-4958-B6B1-CF4494DDF332}");

        static void Reflect(AZ::ReflectContext* context);
        static void GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided);
        static void GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible);
        static void GetRequiredServices(AZ::ComponentDescriptor::DependencyArrayType& required);

        void Activate() override;
        void Deactivate() override;
    };
} // namespace LYShineToShine
