#ifndef GUARD_INFINITY_DUNGEON_H
#define GUARD_INFINITY_DUNGEON_H

// TRUE: "New Game" starts the Infinity Dungeon. FALSE: the original Emerald story.
#define INFINITY_DUNGEON_MODE TRUE

void CB2_InitInfinityStarterSelect(void);
void CB2_InitInfinityIntro(void);
void CB2_InitInfinityTitle(void);
void LoadInfinityDeepSpace(u8 charBase, u8 mapBase);

#endif // GUARD_INFINITY_DUNGEON_H
