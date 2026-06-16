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

/*
 * ParameterManager
 * ----------------
 * Single source of truth for the filter's scalar parameters. This table drives
 * the default values (blur_params_set_defaults) and the properties UI
 * (blur-filter.c, get_properties). The render code reads the values it needs by
 * name explicitly (blur-filter.c, update/render).
 *
 * The mask objects (up to BLUR_MASK_OBJECTS) are NOT in this table; their keys
 * are generated per index (see blur-filter.c). See docs/SPECIFICATION.md.
 */

#pragma once

#include <obs-module.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Effect type (effect_type combo). Order must match the UI list and the
 * technique dispatch in blur-filter.c. See SPECIFICATION.md 3. */
enum blur_type {
	BLUR_TYPE_GAUSS = 0,  /* normal gaussian blur                 */
	BLUR_TYPE_MOTION,     /* directional (motion) blur, angle     */
	BLUR_TYPE_MOSAIC_SQ,  /* square mosaic                        */
	BLUR_TYPE_MOSAIC_TRI, /* triangle mosaic                      */
	BLUR_TYPE_MOSAIC_HEX, /* hexagon mosaic                       */
	BLUR_TYPE_CRYSTAL,    /* crystallize (voronoi)                */
	BLUR_TYPE_DOT,        /* color-halftone style dots            */
};

/* cell_sample combo. */
enum blur_cell_sample {
	BLUR_CELL_CENTER = 0, /* one sample at the cell centre        */
	BLUR_CELL_AVERAGE,    /* averaged samples inside the cell     */
};

/* dot_bg_mode combo. */
enum blur_dot_bg {
	BLUR_DOT_BG_SOURCE = 0, /* dots sit on the original image     */
	BLUR_DOT_BG_CUSTOM,     /* dots sit on dot_bg_color           */
};

/* Maximum number of mask objects (shader unrolls this count). */
#define BLUR_MASK_OBJECTS 16

enum blur_ptype {
	BP_FLOAT,
	BP_BOOL,
	BP_INT,   /* combo list, stored as obs int                  */
	BP_COLOR, /* color picker (with alpha), stored as obs int    */
};

enum blur_section {
	SEC_TYPE,  /* effect type                                    */
	SEC_BASIC, /* size / aspect / angle / cell sample / blend    */
	SEC_DOT,   /* dot-only options                               */
	SEC_COLOR, /* post-effect colour grade                       */
	SEC_MASK,  /* mask toggles + blur + show                     */
};

/* One option for a BP_INT combo (terminated by label_key == NULL). */
struct blur_opt {
	const char *label_key;
	int value;
};

struct blur_pdesc {
	const char *key;
	enum blur_ptype type;
	double min_v;
	double max_v;
	double step_v;
	double def_v;             /* BP_BOOL: 0/1, BP_INT: default value */
	uint32_t def_color;       /* BP_COLOR default (OBS 0xAABBGGRR)   */
	enum blur_section section;
	const char *label_key;    /* locale key for the UI label         */
	const struct blur_opt *opts; /* BP_INT only                      */
};

extern const struct blur_pdesc blur_params[];
extern const size_t blur_params_count;

/* Apply every default value defined in the table to `settings`. */
void blur_params_set_defaults(obs_data_t *settings);

/* Apply default values for the per-index mask objects to `settings`. */
void blur_mask_set_defaults(obs_data_t *settings);

#ifdef __cplusplus
}
#endif
