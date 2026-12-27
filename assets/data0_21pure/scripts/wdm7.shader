textures/wdm7/light_tile
{
	surfaceparm nolightmap
	surfaceparm nomarks
	q3map_lightRGB 1 0.88 0.47
   	qer_editorimage   textures/wdm7/light_tile.png
   	q3map_surfacelight   5000
  	q3map_lightsubdivide   16
	{
		map textures/wdm7/light_tile.png
	}
}



textures/wdm7/oil
{
	qer_editorimage textures/wdm7/oil.png
	surfaceparm noimpact
	surfaceparm slime
	tesssize 64
	deformVertexes wave 64 sin 1 1 0.25 0.6
	{
		map textures/wdm7/oil.png
		tcMod turb 0 .1 0 .1	//texture 'waves'
		tcmod scroll .02 .01
	}
	{
		map textures/wdm7/oil.png
		blendfunc add
		tcMod turb 0 0.1 0 .1	//texture 'waves'
		tcmod scroll .01 .02
	}
}
