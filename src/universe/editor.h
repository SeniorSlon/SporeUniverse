#pragma once
#include "state.h"

namespace native_galaxy::detail {
bool editsPlant(const EditorVisit& visit);
ResourceKey plantAsset(ResourceKey key);
std::vector<ecology::Asset> creations(const EditorVisit& visit);
ecology::Traits creatureTraits(ResourceKey key);
std::pair<unsigned,unsigned> individualTraits(ResourceKey key,bool cell,uint32_t* inheritedColor=nullptr);
void syncLeader(World& world);
bool canEditComposition(const CompositionEdit& edit);
bool canEditPlant(const cPlanetRecord& record);
void openEditor(std::optional<unsigned> branchIndex={},std::optional<NativeSubject> native={},ResourceKey copySource={},
                std::optional<size_t> floraSlot={},std::optional<CompositionEdit> composition={});
const wchar_t* profileName(species_habitat::Profile profile);
bool refreshNativeWildSpecies(const ResourceKey& original,const ResourceKey& key);
void clearFloraBuildPreview(EditorVisit& visit);
void queueEmergenceEditors(uint32_t planet,selection::EmergedBranches branches);
bool openNextEmergenceEditor();
void clearEmergenceEditors();
bool updateEditor(uint32_t mode,bool cancel);
}
