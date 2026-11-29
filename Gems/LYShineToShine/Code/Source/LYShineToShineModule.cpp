/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <AzCore/Memory/SystemAllocator.h>
#include <AzCore/Module/Module.h>
#include "LYShineToShineSystemComponent.h"

namespace LYShineToShine
{
    class LYShineToShineModule
        : public AZ::Module
    {
    public:
        AZ_RTTI(LYShineToShineModule, "{35B44149-CD85-4B78-A85F-6630BB957B28}", AZ::Module);
        AZ_CLASS_ALLOCATOR(LYShineToShineModule, AZ::SystemAllocator);

        LYShineToShineModule()
        {
            m_descriptors.insert(m_descriptors.end(), {
                LYShineToShineSystemComponent::CreateDescriptor(),
            });
        }

        AZ::ComponentTypeList GetRequiredSystemComponents() const override
        {
            return AZ::ComponentTypeList{
                azrtti_typeid<LYShineToShineSystemComponent>(),
            };
        }
    };
} // namespace LYShineToShine

#if defined(O3DE_GEM_NAME)
AZ_DECLARE_MODULE_CLASS(AZ_JOIN(Gem_, O3DE_GEM_NAME), LYShineToShine::LYShineToShineModule)
#else
AZ_DECLARE_MODULE_CLASS(Gem_LYShineToShine, LYShineToShine::LYShineToShineModule)
#endif
