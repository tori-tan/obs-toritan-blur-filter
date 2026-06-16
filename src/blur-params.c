/*
Blur / Mosaic Filter for OBS
Copyright (C) 2026 @toritan <m-torimasu@sunrex.co.jp>

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "blur-params.h"

#include <stdio.h>

/* Combo option tables (NULL-terminated). */
static const struct blur_opt opt_type[] = {
	{"TypeGauss", BLUR_TYPE_GAUSS},      {"TypeMotion", BLUR_TYPE_MOTION},
	{"TypeMosaicSq", BLUR_TYPE_MOSAIC_SQ}, {"TypeMosaicTri", BLUR_TYPE_MOSAIC_TRI},
	{"TypeMosaicHex", BLUR_TYPE_MOSAIC_HEX}, {"TypeCrystal", BLUR_TYPE_CRYSTAL},
	{"TypeDot", BLUR_TYPE_DOT},          {NULL, 0},
};

static const struct blur_opt opt_cell[] = {
	{"CellCenter", BLUR_CELL_CENTER},
	{"CellAverage", BLUR_CELL_AVERAGE},
	{NULL, 0},
};

static const struct blur_opt opt_dotbg[] = {
	{"DotBgSource", BLUR_DOT_BG_SOURCE},
	{"DotBgCustom", BLUR_DOT_BG_CUSTOM},
	{NULL, 0},
};

/* OBS color picker layout is 0xAABBGGRR. Opaque black ("#000000ff"). */
#define COLOR_OPAQUE_BLACK 0xFF000000u

/* clang-format off */
const struct blur_pdesc blur_params[] = {
	/* key            type      min    max    step   def   def_color           section     label_key       opts      */
	{"effect_type",   BP_INT,    0,     0,     0,    BLUR_TYPE_GAUSS, 0,        SEC_TYPE,   "EffectType",   opt_type},

	{"size",          BP_FLOAT,  1.0,  256.0,  1.0,  16.0, 0,                   SEC_BASIC,  "Size",         NULL},
	{"aspect",        BP_FLOAT, -1.0,    1.0,  0.01,  0.0, 0,                   SEC_BASIC,  "Aspect",       NULL},
	{"angle",         BP_FLOAT,  0.0,  360.0,  1.0,   0.0, 0,                   SEC_BASIC,  "Angle",        NULL},
	{"cell_sample",   BP_INT,    0,     0,     0,    BLUR_CELL_CENTER, 0,       SEC_BASIC,  "CellSample",   opt_cell},
	{"crystal_jitter",BP_FLOAT,  0.0,    2.0,  0.01,  1.0, 0,                   SEC_BASIC,  "CrystalJitter",NULL},
	{"blend",         BP_FLOAT,  0.0,    1.0,  0.01,  1.0, 0,                   SEC_BASIC,  "Blend",        NULL},

	{"dot_bg_mode",   BP_INT,    0,     0,     0,    BLUR_DOT_BG_CUSTOM, 0,     SEC_DOT,    "DotBgMode",    opt_dotbg},
	{"dot_bg_color",  BP_COLOR,  0,     0,     0,     0,  COLOR_OPAQUE_BLACK,   SEC_DOT,    "DotBgColor",   NULL},
	{"dot_contrast",  BP_FLOAT,  0.0,    2.0,  0.01,  1.0, 0,                   SEC_DOT,    "DotContrast",  NULL},

	/* Post-effect colour grade (applied to the processed image before compositing). */
	{"color_enable",  BP_BOOL,   0,      1,    1,     1.0, 0,                   SEC_COLOR,  "ColorEnable",  NULL},
	{"brightness",    BP_FLOAT, -1.0,    1.0,  0.01,  0.0, 0,                   SEC_COLOR,  "Brightness",   NULL},
	{"contrast",      BP_FLOAT,  0.0,    2.0,  0.01,  1.0, 0,                   SEC_COLOR,  "Contrast",     NULL},
	{"saturation",    BP_FLOAT,  0.0,    2.0,  0.01,  1.0, 0,                   SEC_COLOR,  "Saturation",   NULL},
	{"hue",           BP_FLOAT, -180.0, 180.0, 1.0,   0.0, 0,                   SEC_COLOR,  "Hue",          NULL},
	{"gamma",         BP_FLOAT,  0.1,    3.0,  0.01,  1.0, 0,                   SEC_COLOR,  "Gamma",        NULL},

	{"mask_enable",       BP_BOOL,  0, 1, 1, 0.0, 0,                            SEC_MASK,   "MaskEnable",      NULL},
	{"mask_invert_base",  BP_BOOL,  0, 1, 1, 0.0, 0,                            SEC_MASK,   "MaskInvertBase",  NULL},
	{"mask_blur",         BP_FLOAT, 0.0, 128.0, 1.0, 0.0, 0,                    SEC_MASK,   "MaskBlur",        NULL},
	{"mask_show",         BP_BOOL,  0, 1, 1, 0.0, 0,                            SEC_MASK,   "MaskShow",        NULL},
};
/* clang-format on */

const size_t blur_params_count = sizeof(blur_params) / sizeof(blur_params[0]);

void blur_params_set_defaults(obs_data_t *settings)
{
	for (size_t i = 0; i < blur_params_count; i++) {
		const struct blur_pdesc *p = &blur_params[i];
		switch (p->type) {
		case BP_BOOL:
			obs_data_set_default_bool(settings, p->key, p->def_v != 0.0);
			break;
		case BP_INT:
			obs_data_set_default_int(settings, p->key, (long long)p->def_v);
			break;
		case BP_COLOR:
			obs_data_set_default_int(settings, p->key, (long long)p->def_color);
			break;
		default:
			obs_data_set_default_double(settings, p->key, p->def_v);
			break;
		}
	}
}

void blur_mask_set_defaults(obs_data_t *settings)
{
	char key[64];
	for (int i = 0; i < BLUR_MASK_OBJECTS; i++) {
		snprintf(key, sizeof(key), "obj%d_enable", i);
		obs_data_set_default_bool(settings, key, false);
		snprintf(key, sizeof(key), "obj%d_shape", i);
		obs_data_set_default_int(settings, key, 0); /* rect */
		snprintf(key, sizeof(key), "obj%d_mode", i);
		obs_data_set_default_int(settings, key, 0); /* add */
		snprintf(key, sizeof(key), "obj%d_x", i);
		obs_data_set_default_double(settings, key, 0.35);
		snprintf(key, sizeof(key), "obj%d_y", i);
		obs_data_set_default_double(settings, key, 0.35);
		snprintf(key, sizeof(key), "obj%d_w", i);
		obs_data_set_default_double(settings, key, 0.30);
		snprintf(key, sizeof(key), "obj%d_h", i);
		obs_data_set_default_double(settings, key, 0.30);
	}
}
