





textures/water/calmwater_vcolor
{
	qer_editorimage textures/world/sh2026/water5_norm
	q3map_globaltexture
	qer_trans .75
	surfaceparm trans
	surfaceparm nonsolid
	surfaceparm water
	surfaceparm nodlight
	q3map_vertexcolor #699e00
	tessSize 512 // tessSize forces the surfaces from different brushes to be merged.
	surfaceparm nolightmap
	//q3map_lightmapsamplesize 32
	sort portal

	if GLSL && portalMaps

	portal
	portalmip 2
	portalnoshadows
	
	{
		material textures/plastic/grey50 - $whiteimage
		rgbgen vertex
		blendfunc filter
	}

	{
		distortion textures/world/sh2026/water5_DUDV textures/world/sh2026/water5_norm
		tcmod scale 0.75 0.75
		tcmod scroll -0.05 -0.05
		blendfunc add
	}

	endif

	if ! GLSL || ! portalMaps

	{
		map textures/world/sh2026/wazzz/water_gloss.jpg
		blendFunc GL_dst_color GL_one
		rgbgen identity
		tcmod scale .75 .75
		tcmod scroll .02 .01
	}

	{
		map $whiteImage
		rgbgen const .0 .3 .4
		alphagen const 0.25
		blendfunc blend
	}

	endif
}


textures/water/watergoo_vcolor
{
	qer_editorimage textures/world/sh2026/water5_norm
	qer_trans .75
	surfaceparm trans
	surfaceparm nonsolid
	surfaceparm water
	surfaceparm nodlight
	tessSize 512 // tessSize forces the surfaces from different brushes to be merged.
	surfaceparm nolightmap
	//q3map_lightmapsamplesize 32
	q3map_vertexcolor #699e00
	sort portal

	if GLSL && portalMaps

	portal // distortion already enforces this.
	portalmip 3
	portalnoshadows

	{
		distortion textures/world/sh2026/water5_DUDV textures/world/sh2026/water5_norm
		
		tcmod scale 0.75 0.75
		tcmod scroll -0.01 -0.01
		alphaGen dot 0.5 1.0
		blendfunc blend
	}

	endif

	if ! GLSL || ! portalMaps
	// use textures/world/bluewater1 as fallback.

	{
		map textures/world/sh/water2.png
		blendFunc GL_dst_color GL_one
		tcmod scale .25 .25
		tcmod scroll .02 .01
	}
	{
		map textures/world/sh/water1.png
		blendFunc GL_dst_color GL_one
		tcmod scale -.25 -.25
		tcmod scroll .02 .02
	}
	{
		map textures/world/sh/pooltint.png
		blendFunc filter
		tcmod scale .5 .5
		tcmod scroll .02 .01
	}

	endif
}


textures/water/bluewaterflat
{
	qer_editorimage textures/world/water/nateswater.tga
	surfaceparm nonsolid
	surfaceparm trans
	surfaceparm water
	cull disable
	tessSize 512 // tessSize forces the surfaces from different brushes to be merged.
	surfaceparm nolightmap
	qer_trans 0.5
	q3map_globaltexture
	
	{
		map textures/world/water/nateswater.tga
		rgbGen identity
		tcMod scale -0.4 -0.4
		tcMod scroll -0.01 -0.012
		tcMod turb 0.25 0.4 1 0.02
		blendfunc blend
	}
	{
		map textures/world/water/nateswater.tga
		blendFunc GL_ONE_MINUS_SRC_ALPHA GL_ONE
		rgbGen const 0.25 0.25 0.25
		tcMod scale 0.5 0.5
		tcMod scroll 0.011 0.009
		tcMod turb 0.15 0.35 1 0.025
	}
	{
		map $lightmap
		blendFunc filter
	}
}


// simple caustics with a cubemap
textures/water/bluewaterenv
{
	qer_editorimage textures/world/water/nateswater.tga
	surfaceparm nonsolid
	surfaceparm trans
	surfaceparm water
	surfaceparm nolightmap
	cull disable
	tessSize 128
	deformVertexes wave 128 sin 0.25 0.75 0 0.5 
	qer_trans 0.5
	q3map_globaltexture
	
	{
		map $cubemap
		alphagen 0.4
		blendfunc blend
	}
	
	{
		map textures/world/water/nateswater.tga
		rgbGen identity
		tcMod scale -0.4 -0.4
		tcMod scroll -0.01 -0.012
		tcMod turb 0.25 0.4 1 0.02
		blendfunc blend
	}
	{
		map textures/world/water/nateswater.tga
		blendFunc GL_ONE_MINUS_SRC_ALPHA GL_ONE
		rgbGen const 0.25 0.25 0.25
		tcMod scale 0.5 0.5
		tcMod scroll 0.011 0.009
		tcMod turb 0.15 0.35 1 0.025
	}
	{
		map $lightmap
		blendFunc filter
	}
}


// This one should be replaced

textures/water/nateswater
{
	qer_editorimage textures/world/water/nateswater.tga
	surfaceparm nonsolid
	surfaceparm trans
	surfaceparm water
	surfaceparm nolightmap
	cull disable
	tessSize 32
	deformVertexes wave 32 sin 0.25 0.75 0 0.5 
	qer_trans 0.5
	q3map_globaltexture
	
	{
		map textures/world/water/nateswater.tga
		rgbGen identity
		tcMod scale -0.4 -0.4
		tcMod scroll -0.01 -0.012
		tcMod turb 0.25 0.4 1 0.02
		blendfunc blend
	}
	{
		map textures/world/water/nateswater.tga
		blendFunc GL_ONE_MINUS_SRC_ALPHA GL_ONE
		rgbGen const 0.25 0.25 0.25
		tcMod scale 0.5 0.5
		tcMod scroll 0.011 0.009
		tcMod turb 0.15 0.35 1 0.025
	}
	{
		map $lightmap
		blendFunc filter
	}
}

