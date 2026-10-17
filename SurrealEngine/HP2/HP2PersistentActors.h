#pragma once

#include <string>

class ULevel;

// HP2 keeps the state of a level's bPersistent actors (opened chests, cutscenes that already played, vines that
// were cut, the characters' Persistent* properties) after Harry leaves it. harry.LoadLevel runs the SavePActors
// console command before travelling, and the state is put back the next time the level loads. The original wrote
// binary "PA" files (ULevelBase::SavePersistentActors); these are text files in the save slot folder.
namespace HP2PersistentActors
{
	void Save(ULevel* level, const std::string& mapName);
	void Load(ULevel* level, const std::string& mapName);

	// New game: forget the saved state of every level in the current slot folder
	void Clear();
}
