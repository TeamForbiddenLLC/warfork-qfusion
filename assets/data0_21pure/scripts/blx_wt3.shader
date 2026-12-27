
textures/blx_wtest3/blx_wt3_pillar3d
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar3d.png

	{
		material textures/blx_wtest3/blx_wt3_pillar3d.png textures/blx_wtest3/blx_wt3_pillar3_norm.png textures/blx_wtest3/blx_wt3_pillar3d_gloss.png
	}
}

textures/blx_wtest3/blx_wt3_lines
{
	qer_editorimage textures/blx_wtest3/blx_wt3_lines.png

	{
		material textures/blx_wtest3/blx_wt3_lines.png textures/blx_wtest3/blx_wt3_lines_norm.png textures/blx_wtest3/blx_wt3_lines_gloss.png
	}
}

textures/blx_wtest3/blx_wt3_surfmetal1
{
	qer_editorimage textures/blx_wtest3/blx_wt3_surfmetal1.png

	{
		material textures/blx_wtest3/blx_wt3_surfmetal1.png $blankBumpImage
	}
}

textures/blx_wtest3/blx_wt3_surfmetal2
{
	qer_editorimage textures/blx_wtest3/blx_wt3_surfmetal2.png

	{
		material textures/blx_wtest3/blx_wt3_surfmetal2.png $blankBumpImage textures/blx_wtest3/blx_wt3_surfmetal_gloss.png
	}
}

textures/blx_wtest3/blx_wt3_surfmetal2_nosolid
{
	qer_editorimage textures/blx_wtest3/blx_wt3_surfmetal2.png
	surfaceparm nonsolid

	{
		material textures/blx_wtest3/blx_wt3_surfmetal2.png $blankBumpImage textures/blx_wtest3/blx_wt3_surfmetal_gloss.png
	}
}

textures/blx_wtest3/blx_wt3_surfmetal3
{
	qer_editorimage textures/blx_wtest3/blx_wt3_surfmetal3.png

	{
		material textures/blx_wtest3/blx_wt3_surfmetal3.png $blankBumpImage textures/blx_wtest3/blx_wt3_surfmetal_gloss.png
	}
}







textures/blx_wtest3/blx_wt3_rock3-switch
{
	qer_editorimage textures/blx_wtest3/blx_wt3_rock3-switch.png

	offsetMappingScale 3

	if deluxe
		{
			material textures/blx_wtest3/blx_wt3_rock3-switch.png textures/blx_wtest3/blx_wt3_rock3_norm.png - textures/blx_wtest3/blx_wt3_rock3-switch-red.png
			rgbGen wave sin 0 1 0 0.2
		}
	endif


	if ! deluxe
		{
			map $lightmap
			rgbGen identity
		}
		{
			map textures/blx_wtest3/blx_wt3_rock3-switch.png
			blendfunc filter
		}
		{
			map textures/blx_wtest3/blx_wt3_rock3-switch-red.png
			rgbGen wave sin 0 1 0 0.2
			blendfunc add
		}
	endif
}


textures/blx_wtest3/blx_wt3_rock3
{
	qer_editorimage textures/blx_wtest3/blx_wt3_rock3.png

	offsetMappingScale 3

	{
		material textures/blx_wtest3/blx_wt3_rock3
	}
}

textures/blx_wtest3/blx_wt3_rock3-grey
{
	qer_editorimage textures/blx_wtest3/blx_wt3_rock3-grey.png

	offsetMappingScale 3

	if deluxe
		{
			material textures/blx_wtest3/blx_wt3_rock3-grey.png textures/blx_wtest3/blx_wt3_rock3_norm.png - textures/blx_wtest3/blx_wt3_rock3-grey-red.png
			rgbGen wave sin 0 1 0 0.2
		}
	endif

	if ! deluxe
		{
			map $lightmap
			rgbGen identity
		}
		{
			map textures/blx_wtest3/blx_wt3_rock3-grey.png
			blendfunc filter
		}
		{
			map textures/blx_wtest3/blx_wt3_rock3-grey-red.png
			rgbGen wave sin 0 1 0 0.2
			blendfunc add
		}

	endif
}

textures/blx_wtest3/blx_wt3_grey
{
	qer_editorimage textures/blx_wtest3/blx_wt3_grey.png

	{
		material textures/blx_wtest3/blx_wt3_grey.png $blankbumpimage
	}
}

textures/blx_wtest3/blx_wt3_grey_nonsolid
{
	qer_editorimage textures/blx_wtest3/blx_wt3_grey.png
	surfaceparm nonsolid
	{
		material textures/blx_wtest3/blx_wt3_grey.png $blankbumpimage
	}
}

textures/blx_wtest3/blx_wt3_floor4_nonsolid
{
	qer_editorimage textures/blx_wtest3/blx_wt3_floor4.png
	surfaceparm nonsolid

	{
		material textures/blx_wtest3/blx_wt3_floor4.png textures/blx_wtest3/blx_wt3_floor4_norm.png
	}
}

// TEAM COLORED SHADERS


textures/blx_wtest3/blx_wt3_pillar2_alpha
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar2.png

if ! deluxe
	{
		map $lightmap
	}
	{
		map textures/blx_wtest3/blx_wt3_pillar2.png
		blendfunc filter
		rgbgen teamColorWave 2 sin 2.5 0 0 0
	}
endif

if deluxe
	{
		material textures/blx_wtest3/blx_wt3_pillar2.png textures/blx_wtest3/blx_wt3_pillar2_norm.png textures/blx_wtest3/blx_wt3_pillar2_gloss.png
		rgbgen teamColorWave 2 sin 2.5 0 0 0
	}

endif
}

textures/blx_wtest3/blx_wt3_pillar2_beta
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar2.png

if ! deluxe
	{
		map $lightmap
	}
	{
		map textures/blx_wtest3/blx_wt3_pillar2.png
		blendfunc filter
		rgbgen teamColorWave 3 sin 2.5 0 0 0
	}
endif

if deluxe
	{
		material textures/blx_wtest3/blx_wt3_pillar2.png textures/blx_wtest3/blx_wt3_pillar2_norm.png textures/blx_wtest3/blx_wt3_pillar2_gloss.png
		rgbgen teamColorWave 3 sin 2.5 0 0 0
	}
endif
}

textures/blx_wtest3/blx_wt3_pillar3_alpha
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar3.png

if ! deluxe
	{
		map $lightmap
	}
	{
		map textures/blx_wtest3/blx_wt3_pillar3.png
		blendfunc filter
		rgbgen teamColorWave 2 sin 2.5 0 0 0
	}
endif

if deluxe
	{
		material textures/blx_wtest3/blx_wt3_pillar3.png textures/blx_wtest3/blx_wt3_pillar3_norm.png textures/blx_wtest3/blx_wt3_pillar3_gloss.png
		rgbgen teamColorWave 2 sin 2.5 0 0 0
	}
endif
}

textures/blx_wtest3/blx_wt3_pillar3_beta
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar3.png

if ! deluxe
	{
		map $lightmap
	}
	{
		map textures/blx_wtest3/blx_wt3_pillar3.png
		blendfunc filter
		rgbgen teamColorWave 3 sin 2.5 0 0 0
	}
endif

if deluxe
	{
		material textures/blx_wtest3/blx_wt3_pillar3.png textures/blx_wtest3/blx_wt3_pillar3_norm.png textures/blx_wtest3/blx_wt3_pillar3_gloss.png
		rgbgen teamColorWave 3 sin 2.5 0 0 0
	}
endif
}

textures/blx_wtest3/blx_wt3_pillar3_alpha2
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar3.png

	{
		map $whiteImage
	}

	{
		map $whiteImage
		alphagen const 0.4
		rgbgen teamcolor 2
		tcMod scale 0.5 4
		blendFunc blend
	}

if ! deluxe

	{
		map $lightmap
		blendFunc filter
	} 
	{
		map textures/blx_wtest3/blx_wt3_pillar3.png
		blendFunc filter
	}

endif

if deluxe

	{
		material textures/blx_wtest3/blx_wt3_pillar3.png textures/blx_wtest3/blx_wt3_pillar3_norm.png textures/blx_wtest3/blx_wt3_pillar3_gloss.png
		rgbgen identity
		blendFunc filter
	}

endif
}

textures/blx_wtest3/blx_wt3_pillar3_beta2
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar3.png

	{
		map $whiteImage
	}

	{
		map $whiteImage
		alphagen const 0.4
		rgbgen teamcolor 3
		tcMod scale 0.5 4
		blendFunc blend
	}

if ! deluxe

	{
		map $lightmap
		blendFunc filter
	} 

	{
		map textures/blx_wtest3/blx_wt3_pillar3.png
		blendFunc filter
	}

endif

if deluxe

	{
		material textures/blx_wtest3/blx_wt3_pillar3.png textures/blx_wtest3/blx_wt3_pillar3_norm.png textures/blx_wtest3/blx_wt3_pillar3_gloss.png
		rgbgen identity
		blendFunc filter
	}

endif
}

textures/blx_wtest3/blx_wt3_pillar_alpha
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar.png

	{
		map $whiteImage
	}

	{
		map $whiteImage
		alphagen const 0.4
		rgbgen teamcolor 2
		tcMod scale 0.5 4
		blendFunc blend
	}

if ! deluxe

	{
		map $lightmap
		blendFunc filter
	} 

	{
		map textures/blx_wtest3/blx_wt3_pillar.png
		blendFunc filter
	}

endif

if deluxe

	{
		material textures/blx_wtest3/blx_wt3_pillar.png textures/blx_wtest3/blx_wt3_pillar_norm.png textures/blx_wtest3/blx_wt3_pillar_gloss.png
		rgbgen identity
		blendFunc filter
	}

endif
}


textures/blx_wtest3/blx_wt3_pillar_beta
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar.png

	{
		map $whiteImage
	}

	{
		map $whiteImage
		alphagen const 0.4
		rgbgen teamcolor 3
		tcMod scale 0.5 4
		blendFunc blend
	}

if ! deluxe

	{
		map $lightmap
		blendFunc filter
	} 

	{
		map textures/blx_wtest3/blx_wt3_pillar.png
		blendFunc filter
	}

endif

if deluxe

	{
		material textures/blx_wtest3/blx_wt3_pillar.png textures/blx_wtest3/blx_wt3_pillar_norm.png textures/blx_wtest3/blx_wt3_pillar_gloss.png
		rgbgen identity
		blendFunc filter
	}

endif
}

textures/blx_wtest3/blx_wt3_pillar_nonsolid
{
	qer_editorimage textures/blx_wtest3/blx_wt3_pillar.png
	surfaceparm nonsolid

	{
		material textures/blx_wtest3/blx_wt3_pillar.png textures/blx_wtest3/blx_wt3_pillar3_norm.png textures/blx_wtest3/blx_wt3_pillar3_gloss.png
	}
}

textures/blx_wtest3/blx_wt3_mud1_tessSize
{
	qer_editorimage textures/blx_wtest3/blx_wt3_mud1.png
	tessSize 256

	{
		material textures/blx_wtest3/blx_wt3_mud1.png
	}
}
