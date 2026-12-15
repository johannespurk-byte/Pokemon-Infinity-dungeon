#ifndef GUARD_INFINITY_DUNGEON_H
#define GUARD_INFINITY_DUNGEON_H

// TRUE: The game consists of the Infinity Dungeon. FALSE: the original Emerald story.
#define INFINITY_DUNGEON_MODE TRUE

void CB2_InitInfinityMenu(void);
void CB2_InitInfinityIntro(void);
void CB2_InitInfinityTitle(void);
void LoadInfinitySave(void);
void UpdateInfinityMusicVolume(void);
void PlayInfinitySE(u16 song);
void PlayInfinityCry(u16 species);
void LoadInfinityDeepSpace(u8 charBase, u8 mapBase);

#endif // GUARD_INFINITY_DUNGEON_H
