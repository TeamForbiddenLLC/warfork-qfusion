textures/grates/fence01
{	
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/fence01.png
	surfaceparm trans
	surfaceparm nomarks
	//surfaceparm	nonsolid
	surfaceparm alphashadow
	cull none
	nopicmip
	nomipmaps
	q3map_lightmapsamplesize 16
	sort alphatest
	
	{
		// notice: 01 doesn't use the gloss map
		material textures/grates/fence01.png textures/grates/fence01_norm.png
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/fence01_noshadow
{	
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/fence01.png
	surfaceparm trans
	surfaceparm nomarks
	cull none
	nopicmip
	nomipmaps
	q3map_lightmapsamplesize 16
	sort alphatest
	
	{
		// notice: 01 doesn't use the gloss map
		material textures/grates/fence01.png textures/grates/fence01_norm.png
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/fence02
{	
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/fence02.png
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	cull none
	nopicmip
	nomipmaps
	q3map_lightmapsamplesize 16
	sort alphatest

	{
		material textures/grates/fence02.png textures/grates/fence01_norm.png textures/grates/fence01_gloss.png
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/fence02_noshadow
{	
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/fence02.png
	surfaceparm trans
	surfaceparm nomarks
	cull none
	nopicmip
	nomipmaps
	q3map_lightmapsamplesize 16
	sort alphatest
	
	{
		material textures/grates/fence02.png textures/grates/fence01_norm.png textures/grates/fence01_gloss.png
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/fence03
{	
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/fence03.png
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	cull none
	nopicmip
	nomipmaps
	q3map_lightmapsamplesize 16
	sort alphatest

	{
		material textures/grates/fence03.png textures/grates/fence01_norm.png textures/grates/fence01_gloss.png
		alphaFunc GE128
		depthWrite
	}
}


textures/grates/fence03_noshadow
{	
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/fence03.png
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	cull none
	nopicmip
	nomipmaps
	q3map_lightmapsamplesize 16
	sort alphatest
	
	{
		material textures/grates/fence03.png 
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/simplegrid
{
	qer_editorimage textures/grates/simplegrid.png
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest
	smallestmipmapsize 8
	glossExponent 100
	glossIntensity 0.25

	{
		material textures/grates/simplegrid.png $blankBumpImage $whiteimage
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/grid02
{
	qer_editorimage textures/grates/grid02.png
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	nomipmaps
	sort alphatest

	{
		material textures/grates/grid02.png
		alphaFunc GE128
		depthWrite
	}
}



textures/grates/grid03
{
	qer_editorimage textures/grates/grid03
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	nomipmaps
	sort alphatest
	
	{
		material textures/grates/grid03
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/grid03_blue
{
	qer_editorimage textures/grates/grid03_blue
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	nomipmaps
	sort alphatest
	
	{
		material textures/grates/grid03_blue
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/grid03_orange
{
	qer_editorimage textures/grates/grid03_orange
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	nomipmaps
	sort alphatest
	
	{
		material textures/grates/grid03_orange
		alphaFunc GE128
		depthWrite
	}
}

textures/grates/grid04
{
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/preview/grid04.tga
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest
	smallestmipmapsize 8
	glossExponent 100
	glossIntensity 0.25

	{
		material textures/grates/grid04.png textures/grates/grid04_norm $whiteimage
		tcMod scale 2 2
		alphaFunc GE128
		depthWrite
	}
}


textures/grates/grid06
{
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/preview/grid06.tga
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest

	{
		material textures/grates/grid06.png textures/grates/grid05_norm.png
		tcMod scale 2 2
		alphafunc GE128
		depthWrite
	}
}

textures/grates/grid05
{
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/preview/grid05.tga
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest
	offsetmappingScale 2.5

	{
		material textures/grates/grid05 textures/grates/grid05_norm textures/grates/grid05_gloss
		tcMod scale 2 2
		alphafunc GE128
		depthWrite
	}
}

textures/grates/gratehzh
{
	qer_editorimage textures/grates/gratehzh
	qer_alphafunc gequal 0.5
	surfaceparm metalsteps
	surfaceparm alphashadow
	surfaceparm nomarks
	surfaceparm nolightmap
	surfaceparm trans
	nopicmip
	cull none
	sort alphatest

	{
		map textures/grates/gratehzh
		rgbgen vertex
		alphafunc GE128
		depthWrite
	}
}

textures/grates/stairs1
{
	qer_editorimage textures/grates/stairs1
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest

	{
		material
		alphafunc GE128
		depthwrite
	}
}

textures/grates/stairs1ex
{
	qer_editorimage textures/grates/stairs1ex
	qer_alphafunc gequal 0.5
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest

	{
		material
		alphafunc GE128
		depthwrite
	}
}

textures/grates/stairs1ex_vc
{
	qer_alphafunc gequal 0.5
	qer_editorimage textures/grates/stairs1ex_vc.tga
	surfaceparm trans
	surfaceparm nomarks
	surfaceparm alphashadow
	q3map_vertexcolor 0.243137 0.25098 0.254902
	//cull none // q3map_doubleside creates a backside now.
	q3map_doubleside
	nopicmip
	sort alphatest

	{
		material textures/grates/stairs1ex_vc textures/grates/stairs1ex_norm textures/grates/stairs1ex_gloss
		rgbgen vertex
		alphafunc GE128
		depthWrite
	}
}