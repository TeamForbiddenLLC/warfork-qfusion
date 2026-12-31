#ifndef CG_HUD_MANAGER_H
#define CG_HUD_MANAGER_H

void CG_HudInit( void );
void CG_HudShutdown( void );
void CG_HudCheckChanges( void );
void CG_HudReloadActive( void );
void CG_HudDrawActive( void );
bool CG_HudIsNativeActive( void );

#endif // CG_HUD_MANAGER_H
