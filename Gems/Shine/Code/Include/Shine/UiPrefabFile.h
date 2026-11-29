/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <AzCore/Outcome/Outcome.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>
#include <AzCore/std/string/string_view.h>

namespace AZ
{
    class Entity;
    class JsonRegistrationContext;
    class SerializeContext;
}

//! Reading and writing .uiprefab files.
//!
//! A .uiprefab is a reusable set of UI elements: one or more top-level elements and all of their descendants. The
//! file is JSON in the layout the engine uses for the entities of a .prefab:
//!
//!     { "Entities": { "Entity_[<entity id>]": { <AZ::Entity as JSON> }, ... } }
//!
//! The UI Editor saves the selection as a .uiprefab and instantiates .uiprefab files into a canvas, the Shine asset
//! builder turns each .uiprefab into a .spawnable product for UiSpawnerComponent, and LYShineToShine writes one for
//! every UI slice it converts.
namespace UiPrefabFile
{
    inline constexpr const char* Extension = "uiprefab";
    inline constexpr const char* DotExtension = ".uiprefab";

    //! Serialize the entities to .uiprefab JSON. The caller passes every entity to save, descendants included.
    //! Null contexts are looked up on the ComponentApplicationBus.
    AZ::Outcome<AZStd::string, AZStd::string> SaveToString(
        const AZStd::vector<AZ::Entity*>& entities,
        AZ::SerializeContext* serializeContext = nullptr,
        AZ::JsonRegistrationContext* registrationContext = nullptr);

    //! Create the entities stored in .uiprefab JSON. The caller owns the returned entities, which keep the ids stored
    //! in the file and are not initialized. Null contexts are looked up on the ComponentApplicationBus.
    AZ::Outcome<AZStd::vector<AZ::Entity*>, AZStd::string> LoadFromString(
        AZStd::string_view json,
        AZ::SerializeContext* serializeContext = nullptr,
        AZ::JsonRegistrationContext* registrationContext = nullptr);

    //! Read a .uiprefab file from disk and create its entities, see LoadFromString.
    AZ::Outcome<AZStd::vector<AZ::Entity*>, AZStd::string> LoadFromFile(
        const char* path,
        AZ::SerializeContext* serializeContext = nullptr,
        AZ::JsonRegistrationContext* registrationContext = nullptr);

    //! The entities in the list that are not a child element of another entity in the list
    AZStd::vector<AZ::Entity*> FindTopLevelEntities(const AZStd::vector<AZ::Entity*>& entities);
} // namespace UiPrefabFile
