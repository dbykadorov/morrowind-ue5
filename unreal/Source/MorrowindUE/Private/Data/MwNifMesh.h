#pragma once

#include "CoreMinimal.h"
#include "Data/MwGlb.h"
#include "Data/MwMaterialDesc.h"

struct FMwNif;

// The mesh of a NIF as the Blender pipeline makes it (blender_nif_to_glb.py over io_scene_mw; rules in
// docs/design/2026-10-09-runtime-step8-nif-rules.md): the visible shapes in the space of the root, one section per
// material description, slots named "mw_<sha1[:12]>" of the description. Unreal axes, cm.
bool MwNifToMesh(const FMwNif& Nif, FMwGlbMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error);

// The description of a slot as json.dumps(record, sort_keys=True) of material_record; the slot name hashes it.
FString MwSlotRecordJson(const FString& Texture, const FString& Alpha, TOptional<double> AlphaThreshold, bool bVertexColors, bool bTwoSided);
FName MwSlotName(const FString& RecordJson);
// The texture of a NIF as the Blender material records it: "textures/<path>", lower case, '/'.
FString MwNifTexturePath(const FString& FileName);
