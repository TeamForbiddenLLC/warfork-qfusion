
textures/terrain/drymud1
{
	qer_editorimage textures/terrain/drymud1.png
	//q3map_deluxe_minangle 30
	offsetMappingScale 1
	q3map_bevel_convexwidth 4
	q3map_bevel_concavewidth 4
	surfaceparm dust

	{
		material textures/terrain/drymud1.png textures/terrain/drymud1_norm.png
	}
}

textures/terrain/sand
{
	qer_editorimage textures/terrain/sand.png
	q3map_bevel_convexwidth 4.5
	q3map_bevel_concavewidth 4
	offsetMappingScale 2
	surfaceparm dust

	{
		material textures/terrain/sand.png textures/terrain/sand_norm.png
	}
}


textures/terrain/rocks001_512x512
{
	qer_editorimage textures/terrain/rocks001_512x512.png
	q3map_deluxe_minangle 32
	q3map_bevel_convexwidth 4.5
	q3map_bevel_concavewidth 4
	offsetmappingscale 2
	surfaceparm dust

	{
		material textures/terrain/rocks001_1024x1024.png textures/terrain/rocks001_1024x1024_norm.png
	}
}

textures/terrain/rocks002_512x512
{
	qer_editorimage textures/terrain/rocks002_512x512.png
	q3map_deluxe_minangle 32
	q3map_bevel_convexwidth 4.5
	q3map_bevel_concavewidth 4
	offsetmappingscale 3
	surfaceparm dust

	{
		material textures/terrain/rocks002_512x512.png textures/terrain/rocks001_1024x1024_norm.png
	}
}

textures/terrain/rocks002_dectrans
{
	qer_editorimage textures/terrain/previews/rocks002_dectrans_preview.jpg
	//qer_trans 0.5
	qer_alphafunc gequal 0.5
	surfaceparm nomarks
	surfaceparm nodlight
	surfaceparm nonsolid
	surfaceparm trans
	polygonOffset
	q3map_deluxe_minangle 32
	surfaceparm dust

	{
		material textures/terrain/rocks002_dectrans textures/terrain/rocks002_dectrans_norm
		blendfunc blend
		alphagen vertex
	}
}

textures/terrain/rockwall01
{
	qer_editorimage textures/terrain/rockwall01.png
	q3map_deluxe_minangle 35
	q3map_bevel_convexwidth 4
	q3map_bevel_concavewidth 4

	{
		material textures/terrain/rockwall01_1024x1024.png textures/terrain/rockwall01_1024x1024_norm.png
	}
}

textures/terrain/drydirtdark
{
	qer_editorimage textures/terrain/drydirtdark
	q3map_deluxe_minangle 30
	q3map_bevel_convexwidth 4
	q3map_bevel_concavewidth 4

	{
		material textures/terrain/drydirtdark textures/terrain/drydirtdark_norm -
	}
}

textures/terrain/chipped_dirt
{
	qer_editorimage textures/terrain/chipped_dirt
	q3map_bevel_convexwidth 6
	q3map_bevel_concavewidth 4
	offsetMappingScale 2.5

	{
		material textures/terrain/chipped_dirt textures/terrain/chipped_dirt_norm -
		tcMod scale 3 3
	}
}

textures/terrain/chipped_dirt_grey
{
	qer_editorimage textures/terrain/chipped_dirt_grey
	q3map_bevel_convexwidth 6
	q3map_bevel_concavewidth 4
	offsetMappingScale 1.5

	{
		material textures/terrain/chipped_dirt_grey textures/terrain/chipped_dirt_norm -
		tcMod scale 3 3
	}
}