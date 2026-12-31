#ifndef RI_POGO_BUFFER_H
#define RI_POGO_BUFFER_H

#include "ri_types.h"

// Two same-sized color targets that swap roles between post-processing passes: one is rendered into while
// the other, holding the previous pass's output, is sampled.
struct RI_PogoBuffer {
	uint16_t attachmentIndex;
	struct RITexture_s textures[2];
	struct RITextureView_s views[2];
};

void RI_PogoBufferInit( struct RIDevice_s *device, struct RI_PogoBuffer *pogo, uint32_t width, uint32_t height, uint32_t format );
void RI_PogoBufferDestroy( struct RIDevice_s *device, struct RI_PogoBuffer *pogo );
void RI_PogoBufferToggle( struct RIDevice_s *device, struct RI_PogoBuffer *pogo, struct RICmd_s *handle );
// Fills two barriers that discard both targets and put them in their starting roles. For the start of a frame.
void RI_PogoBufferResetBarriers( const struct RI_PogoBuffer *pogo, struct RIImageBarrier_s barriers[2] );

static inline struct RITextureView_s *RI_PogoBufferAttachment( struct RI_PogoBuffer *pogo )
{
	return &pogo->views[pogo->attachmentIndex];
}

static inline struct RITextureView_s *RI_PogoBufferShaderResource( struct RI_PogoBuffer *pogo )
{
	return &pogo->views[( pogo->attachmentIndex + 1 ) % 2];
}

#endif
