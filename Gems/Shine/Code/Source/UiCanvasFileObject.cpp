/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#include <Shine/UiCanvasFileObject.h>
#include <Shine/UiPrefabInstance.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/IO/GenericStreams.h>
#include <AzCore/Serialization/Utils.h>
#include <AzCore/std/string/conversions.h>

namespace
{
    //! The UiCanvasFileObject version that Shine writes. Earlier versions were written by LyShine and store the
    //! canvas elements in a root slice (versions 1-3, or no UiCanvasFileObject at all in canvases from before it).
    constexpr unsigned int CurrentCanvasFileVersion = 4;

    //! The version of the UiCanvasFileObject at the top of an XML canvas, or 0 if the top-level object is something
    //! else (canvases from before UiCanvasFileObject start with an AZ::Entity or an <Entity> tag).
    unsigned int FindCanvasFileVersion(AZStd::string_view text)
    {
        // The first <Class ...> tag is the top-level object
        size_t tagStart = text.find("<Class ");
        if (tagStart == AZStd::string_view::npos)
        {
            return 0;
        }
        AZStd::string_view tag = text.substr(tagStart, text.find('>', tagStart) - tagStart);

        // Its type is the UiCanvasFileObject type id (older canvases name the class "CanvasFileObject")
        if (tag.find("{1F02632F-F113-49B1-85AD-8CD0FA78B8AA}") == AZStd::string_view::npos)
        {
            return 0;
        }

        size_t versionStart = tag.find("version=\"");
        if (versionStart == AZStd::string_view::npos)
        {
            return 0;
        }
        versionStart += 9;
        return static_cast<unsigned int>(AZStd::stoi(AZStd::string(tag.substr(versionStart, tag.find('"', versionStart) - versionStart))));
    }
} // namespace

////////////////////////////////////////////////////////////////////////////////////////////////////
UiCanvasFileObject::~UiCanvasFileObject()
{
    for (AZ::Entity* entity : m_childEntities)
    {
        delete entity;
    }
    m_childEntities.clear();
    delete m_canvasEntity;
    m_canvasEntity = nullptr;
}

////////////////////////////////////////////////////////////////////////////////////////////////
// Load a serialized stream. Canvases saved by LyShine are refused with an error that says how to upgrade them.
UiCanvasFileObject* UiCanvasFileObject::LoadCanvasFromStream(AZ::IO::GenericStream& stream, const AZ::ObjectStream::FilterDescriptor& filterDesc)
{
    const size_t fileSize = stream.GetLength() - stream.GetCurPos();
    if (fileSize == 0)
    {
        AZ_Error("UI", false, "UI canvas file %s is zero bytes on disk, and cannot be loaded.", stream.GetFilename());
        return nullptr;
    }

    AZStd::vector<char> buffer(fileSize);
    if (stream.Read(fileSize, buffer.data()) != fileSize)
    {
        AZ_Error("UI", false, "UI canvas file %s could not be read.", stream.GetFilename());
        return nullptr;
    }

    // Only XML canvases can come from LyShine; binary streams (e.g. a canvas in the cache) are always current
    const AZStd::string_view text(buffer.data(), buffer.size());
    if (text.starts_with("<ObjectStream"))
    {
        const unsigned int version = FindCanvasFileVersion(text);
        if (version < CurrentCanvasFileVersion)
        {
            AZ_Error("UI", false,
                "UI canvas file %s was saved by LyShine (canvas format %u) and must be upgraded before Shine can load it. "
                "Enable the LYShineToShine gem and run the upgrade_canvases console command on its folder; see "
                "Gems/LYShineToShine/README.md.",
                stream.GetFilename(), version);
            return nullptr;
        }
    }

    AZ::IO::MemoryStream memoryStream(buffer.data(), buffer.size());
    return AZ::Utils::LoadObjectFromStream<UiCanvasFileObject>(memoryStream, nullptr, filterDesc);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiCanvasFileObject::SaveCanvasToStream(AZ::IO::GenericStream& stream, UiCanvasFileObject* canvasFileObject)
{
    AZ::Utils::SaveObjectToStream<UiCanvasFileObject>(stream, AZ::DataStream::ST_XML, canvasFileObject);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
AZ::Entity* UiCanvasFileObject::LoadCanvasEntitiesFromStream(
    AZ::IO::GenericStream& stream,
    AZStd::vector<AZ::Entity*>& childEntities,
    AZStd::vector<UiPrefabInstance>& prefabInstances)
{
    AZ::Entity* canvasEntity = nullptr;

    UiCanvasFileObject* fileObject = AZ::Utils::LoadObjectFromStream<UiCanvasFileObject>(stream);
    if (fileObject && fileObject->m_canvasEntity)
    {
        canvasEntity = fileObject->m_canvasEntity;
        childEntities = AZStd::move(fileObject->m_childEntities);
        prefabInstances = AZStd::move(fileObject->m_prefabInstances);

        // Prevent the file object destructor from deleting these
        fileObject->m_canvasEntity = nullptr;
        fileObject->m_childEntities.clear();
    }

    delete fileObject;

    return canvasEntity;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void UiCanvasFileObject::Reflect(AZ::ReflectContext* context)
{
    UiPrefabInstance::Reflect(context);

    AZ::SerializeContext* serializeContext = azrtti_cast<AZ::SerializeContext*>(context);

    if (serializeContext)
    {
        serializeContext->Class<UiCanvasFileObject>()
            ->Version(CurrentCanvasFileVersion)
            ->Field("CanvasEntity", &UiCanvasFileObject::m_canvasEntity)
            ->Field("ChildEntities", &UiCanvasFileObject::m_childEntities)
            ->Field("PrefabInstances", &UiCanvasFileObject::m_prefabInstances);
    }
}
