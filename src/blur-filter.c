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

#include "blur-filter.h"
#include "blur-params.h"
#include <plugin-support.h>

#include <graphics/vec2.h>
#include <graphics/vec4.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

struct blur_filter {
	obs_source_t *context;

	gs_effect_t *effect;

	/* intermediate targets */
	gs_texrender_t *src;   /* captured original                       */
	gs_texrender_t *proc;  /* processed result                        */
	gs_texrender_t *mask;  /* mask coverage (R)                       */
	gs_texrender_t *maskB; /* blurred-mask destination                */
	gs_texrender_t *ppA;   /* blur ping-pong A                        */
	gs_texrender_t *ppB;   /* blur ping-pong B                        */

	/* cached shader parameter handles */
	gs_eparam_t *p_image;
	gs_eparam_t *p_orig_tex;
	gs_eparam_t *p_mask_tex;
	gs_eparam_t *p_texel;
	gs_eparam_t *p_uv_size;
	gs_eparam_t *p_proc_size;
	gs_eparam_t *p_blur_texels;
	gs_eparam_t *p_blur_dir;
	gs_eparam_t *p_angle;
	gs_eparam_t *p_cell_sample;
	gs_eparam_t *p_crystal_jitter;
	gs_eparam_t *p_blend;
	gs_eparam_t *p_dot_bg_mode;
	gs_eparam_t *p_dot_bg_color;
	gs_eparam_t *p_dot_contrast;
	gs_eparam_t *p_use_mask;
	gs_eparam_t *p_mask_base;
	gs_eparam_t *p_mask_objs;
	gs_eparam_t *p_mask_meta;
	gs_eparam_t *p_color_enable;
	gs_eparam_t *p_brightness;
	gs_eparam_t *p_contrast;
	gs_eparam_t *p_saturation;
	gs_eparam_t *p_hue;
	gs_eparam_t *p_gamma;

	/* cached values from update() */
	int effect_type;
	float size;
	float aspect;
	float size_x; /* derived cell/blur extent in px (X)               */
	float size_y; /* derived cell/blur extent in px (Y)               */
	float angle;  /* radians                                          */
	float blend;
	int cell_sample;
	float crystal_jitter;
	int dot_bg_mode;
	struct vec4 dot_bg_color;
	float dot_contrast;
	bool mask_enable;
	bool mask_invert_base;
	float mask_blur;
	bool mask_show;

	/* post-effect colour grade */
	float color_enable;
	float brightness;
	float contrast;
	float saturation;
	float hue; /* radians */
	float gamma;

	float mask_objs[BLUR_MASK_OBJECTS * 4]; /* x, y, w, h                  */
	float mask_meta[BLUR_MASK_OBJECTS * 4]; /* shape, mode, enable, unused */
};

/* ------------------------------------------------------------------ */
/* UI sections                                                         */
/* ------------------------------------------------------------------ */
struct sec_info {
	enum blur_section section;
	const char *group_key;
	const char *label_key;
};

static const struct sec_info sections[] = {
	{SEC_BASIC, "grp_basic", "SectionBasic"},
	{SEC_DOT, "grp_dot", "SectionDot"},
	{SEC_COLOR, "grp_color", "SectionColor"},
	{SEC_MASK, "grp_mask", "SectionMask"},
};
static const size_t sections_count = sizeof(sections) / sizeof(sections[0]);

/* ------------------------------------------------------------------ */
/* Properties UI                                                       */
/* ------------------------------------------------------------------ */

static bool type_is_mosaic(int t)
{
	return t == BLUR_TYPE_MOSAIC_SQ || t == BLUR_TYPE_MOSAIC_TRI || t == BLUR_TYPE_MOSAIC_HEX ||
	       t == BLUR_TYPE_CRYSTAL;
}

static void add_param_prop(obs_properties_t *p, const struct blur_pdesc *d)
{
	const char *label = obs_module_text(d->label_key);
	switch (d->type) {
	case BP_BOOL:
		obs_properties_add_bool(p, d->key, label);
		break;
	case BP_INT: {
		obs_property_t *lst =
			obs_properties_add_list(p, d->key, label, OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
		for (const struct blur_opt *o = d->opts; o && o->label_key; o++)
			obs_property_list_add_int(lst, obs_module_text(o->label_key), o->value);
		break;
	}
	case BP_COLOR:
		obs_properties_add_color_alpha(p, d->key, label);
		break;
	default:
		obs_properties_add_float_slider(p, d->key, label, d->min_v, d->max_v, d->step_v);
		break;
	}
}

/* Toggle type-dependent controls: angle (motion), cell sample (mosaics),
 * and the whole Dot section. */
static void apply_type_visibility(obs_properties_t *props, int type)
{
	obs_property_t *angle = obs_properties_get(props, "angle");
	if (angle)
		obs_property_set_visible(angle, type == BLUR_TYPE_MOTION || type == BLUR_TYPE_DOT);

	obs_property_t *cell = obs_properties_get(props, "cell_sample");
	if (cell)
		obs_property_set_visible(cell, type_is_mosaic(type));

	obs_property_t *cj = obs_properties_get(props, "crystal_jitter");
	if (cj)
		obs_property_set_visible(cj, type == BLUR_TYPE_CRYSTAL);

	obs_property_t *dot = obs_properties_get(props, "grp_dot");
	if (dot)
		obs_property_set_visible(dot, type == BLUR_TYPE_DOT);
}

static bool type_modified(obs_properties_t *props, obs_property_t *prop, obs_data_t *settings)
{
	UNUSED_PARAMETER(prop);
	apply_type_visibility(props, (int)obs_data_get_int(settings, "effect_type"));
	return true;
}

/* Show/hide the per-object groups when the mask is toggled. */
static void apply_mask_visibility(obs_properties_t *props, bool enabled)
{
	char key[64];
	for (int i = 0; i < BLUR_MASK_OBJECTS; i++) {
		snprintf(key, sizeof(key), "obj_grp_%d", i);
		obs_property_t *g = obs_properties_get(props, key);
		if (g)
			obs_property_set_visible(g, enabled);
	}
}

static bool mask_enable_modified(obs_properties_t *props, obs_property_t *prop, obs_data_t *settings)
{
	UNUSED_PARAMETER(prop);
	apply_mask_visibility(props, obs_data_get_bool(settings, "mask_enable"));
	return true;
}

static void add_mask_object_group(obs_properties_t *parent, int i)
{
	char key[64];
	char grpkey[64];
	obs_properties_t *child = obs_properties_create();

	snprintf(key, sizeof(key), "obj%d_enable", i);
	obs_properties_add_bool(child, key, obs_module_text("ObjEnable"));

	snprintf(key, sizeof(key), "obj%d_shape", i);
	obs_property_t *shape =
		obs_properties_add_list(child, key, obs_module_text("ObjShape"), OBS_COMBO_TYPE_LIST,
					OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(shape, obs_module_text("ShapeRect"), 0);
	obs_property_list_add_int(shape, obs_module_text("ShapeEllipse"), 1);

	snprintf(key, sizeof(key), "obj%d_mode", i);
	obs_property_t *mode =
		obs_properties_add_list(child, key, obs_module_text("ObjMode"), OBS_COMBO_TYPE_LIST,
					OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(mode, obs_module_text("ModeAdd"), 0);
	obs_property_list_add_int(mode, obs_module_text("ModeRemove"), 1);

	snprintf(key, sizeof(key), "obj%d_x", i);
	obs_properties_add_float_slider(child, key, obs_module_text("ObjX"), 0.0, 1.0, 0.001);
	snprintf(key, sizeof(key), "obj%d_y", i);
	obs_properties_add_float_slider(child, key, obs_module_text("ObjY"), 0.0, 1.0, 0.001);
	snprintf(key, sizeof(key), "obj%d_w", i);
	obs_properties_add_float_slider(child, key, obs_module_text("ObjW"), 0.0, 1.0, 0.001);
	snprintf(key, sizeof(key), "obj%d_h", i);
	obs_properties_add_float_slider(child, key, obs_module_text("ObjH"), 0.0, 1.0, 0.001);

	char label[64];
	snprintf(label, sizeof(label), "%s %d", obs_module_text("MaskObject"), i + 1);
	snprintf(grpkey, sizeof(grpkey), "obj_grp_%d", i);
	obs_properties_add_group(parent, grpkey, label, OBS_GROUP_NORMAL, child);
}

static obs_properties_t *blur_get_properties(void *data)
{
	struct blur_filter *f = data;
	obs_properties_t *props = obs_properties_create();

	/* Effect type at the very top. */
	const struct blur_pdesc *type_desc = &blur_params[0]; /* effect_type */
	obs_property_t *type_prop =
		obs_properties_add_list(props, type_desc->key, obs_module_text(type_desc->label_key),
					OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	for (const struct blur_opt *o = type_desc->opts; o && o->label_key; o++)
		obs_property_list_add_int(type_prop, obs_module_text(o->label_key), o->value);
	obs_property_set_modified_callback(type_prop, type_modified);

	/* Parameter sections (Basic / Dot / Mask). */
	for (size_t s = 0; s < sections_count; s++) {
		obs_properties_t *child = obs_properties_create();
		for (size_t i = 0; i < blur_params_count; i++) {
			if (blur_params[i].section != sections[s].section)
				continue;
			add_param_prop(child, &blur_params[i]);
			if (strcmp(blur_params[i].key, "mask_enable") == 0) {
				obs_property_t *me = obs_properties_get(child, "mask_enable");
				if (me)
					obs_property_set_modified_callback(me, mask_enable_modified);
			}
		}
		obs_properties_add_group(props, sections[s].group_key, obs_module_text(sections[s].label_key),
					 OBS_GROUP_NORMAL, child);

		/* Mask object slots live under the Mask section. */
		if (sections[s].section == SEC_MASK) {
			for (int i = 0; i < BLUR_MASK_OBJECTS; i++)
				add_mask_object_group(props, i);
		}
	}

	/* Initial visibility from current settings. */
	int type = BLUR_TYPE_GAUSS;
	bool mask_on = false;
	if (f) {
		obs_data_t *s = obs_source_get_settings(f->context);
		type = (int)obs_data_get_int(s, "effect_type");
		mask_on = obs_data_get_bool(s, "mask_enable");
		obs_data_release(s);
	}
	apply_type_visibility(props, type);
	apply_mask_visibility(props, mask_on);

	return props;
}

static void blur_get_defaults(obs_data_t *settings)
{
	blur_params_set_defaults(settings);
	blur_mask_set_defaults(settings);
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

static const char *blur_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("BlurFilterName");
}

static void blur_update(void *data, obs_data_t *settings)
{
	struct blur_filter *f = data;

	f->effect_type = (int)obs_data_get_int(settings, "effect_type");
	f->size = (float)obs_data_get_double(settings, "size");
	f->aspect = (float)obs_data_get_double(settings, "aspect");
	f->angle = (float)(obs_data_get_double(settings, "angle") * M_PI / 180.0);
	f->blend = (float)obs_data_get_double(settings, "blend");
	f->cell_sample = (int)obs_data_get_int(settings, "cell_sample");
	f->crystal_jitter = (float)obs_data_get_double(settings, "crystal_jitter");
	f->dot_bg_mode = (int)obs_data_get_int(settings, "dot_bg_mode");
	vec4_from_rgba(&f->dot_bg_color, (uint32_t)obs_data_get_int(settings, "dot_bg_color"));
	f->dot_contrast = (float)obs_data_get_double(settings, "dot_contrast");
	f->mask_enable = obs_data_get_bool(settings, "mask_enable");
	f->mask_invert_base = obs_data_get_bool(settings, "mask_invert_base");
	f->mask_blur = (float)obs_data_get_double(settings, "mask_blur");
	f->mask_show = obs_data_get_bool(settings, "mask_show");

	f->color_enable = obs_data_get_bool(settings, "color_enable") ? 1.0f : 0.0f;
	f->brightness = (float)obs_data_get_double(settings, "brightness");
	f->contrast = (float)obs_data_get_double(settings, "contrast");
	f->saturation = (float)obs_data_get_double(settings, "saturation");
	f->hue = (float)(obs_data_get_double(settings, "hue") * M_PI / 180.0);
	f->gamma = (float)obs_data_get_double(settings, "gamma");

	/* Split the size into X/Y while preserving the overall "area" so the aspect
	 * slider only stretches the shape (SPECIFICATION.md 4.2). The slider is
	 * symmetric (-1..0..1, 0 = square); the X:Y ratio is 10^aspect, so +/-1
	 * reaches ~1000% (10x). */
	float ratio = powf(10.0f, f->aspect);
	float root = sqrtf(ratio);
	f->size_x = f->size / root;
	f->size_y = f->size * root;

	char key[64];
	for (int i = 0; i < BLUR_MASK_OBJECTS; i++) {
		snprintf(key, sizeof(key), "obj%d_x", i);
		f->mask_objs[i * 4 + 0] = (float)obs_data_get_double(settings, key);
		snprintf(key, sizeof(key), "obj%d_y", i);
		f->mask_objs[i * 4 + 1] = (float)obs_data_get_double(settings, key);
		snprintf(key, sizeof(key), "obj%d_w", i);
		f->mask_objs[i * 4 + 2] = (float)obs_data_get_double(settings, key);
		snprintf(key, sizeof(key), "obj%d_h", i);
		f->mask_objs[i * 4 + 3] = (float)obs_data_get_double(settings, key);

		snprintf(key, sizeof(key), "obj%d_shape", i);
		f->mask_meta[i * 4 + 0] = (float)obs_data_get_int(settings, key);
		snprintf(key, sizeof(key), "obj%d_mode", i);
		f->mask_meta[i * 4 + 1] = (float)obs_data_get_int(settings, key);
		snprintf(key, sizeof(key), "obj%d_enable", i);
		f->mask_meta[i * 4 + 2] = obs_data_get_bool(settings, key) ? 1.0f : 0.0f;
		f->mask_meta[i * 4 + 3] = 0.0f;
	}
}

static void blur_load_effect(struct blur_filter *f)
{
	char *path = obs_module_file("effects/blur.effect");
	char *errors = NULL;

	obs_enter_graphics();
	f->effect = path ? gs_effect_create_from_file(path, &errors) : NULL;
	if (f->effect) {
		f->p_image = gs_effect_get_param_by_name(f->effect, "image");
		f->p_orig_tex = gs_effect_get_param_by_name(f->effect, "orig_tex");
		f->p_mask_tex = gs_effect_get_param_by_name(f->effect, "mask_tex");
		f->p_texel = gs_effect_get_param_by_name(f->effect, "texel");
		f->p_uv_size = gs_effect_get_param_by_name(f->effect, "uv_size");
		f->p_proc_size = gs_effect_get_param_by_name(f->effect, "proc_size");
		f->p_blur_texels = gs_effect_get_param_by_name(f->effect, "blur_texels");
		f->p_blur_dir = gs_effect_get_param_by_name(f->effect, "blur_dir");
		f->p_angle = gs_effect_get_param_by_name(f->effect, "angle");
		f->p_cell_sample = gs_effect_get_param_by_name(f->effect, "cell_sample");
		f->p_crystal_jitter = gs_effect_get_param_by_name(f->effect, "crystal_jitter");
		f->p_blend = gs_effect_get_param_by_name(f->effect, "blend");
		f->p_dot_bg_mode = gs_effect_get_param_by_name(f->effect, "dot_bg_mode");
		f->p_dot_bg_color = gs_effect_get_param_by_name(f->effect, "dot_bg_color");
		f->p_dot_contrast = gs_effect_get_param_by_name(f->effect, "dot_contrast");
		f->p_use_mask = gs_effect_get_param_by_name(f->effect, "use_mask");
		f->p_mask_base = gs_effect_get_param_by_name(f->effect, "mask_base");
		f->p_mask_objs = gs_effect_get_param_by_name(f->effect, "mask_objs");
		f->p_mask_meta = gs_effect_get_param_by_name(f->effect, "mask_meta");
		f->p_color_enable = gs_effect_get_param_by_name(f->effect, "color_enable");
		f->p_brightness = gs_effect_get_param_by_name(f->effect, "brightness");
		f->p_contrast = gs_effect_get_param_by_name(f->effect, "contrast");
		f->p_saturation = gs_effect_get_param_by_name(f->effect, "saturation");
		f->p_hue = gs_effect_get_param_by_name(f->effect, "hue");
		f->p_gamma = gs_effect_get_param_by_name(f->effect, "gamma");
	}
	f->src = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->proc = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->mask = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->maskB = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->ppA = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	f->ppB = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	obs_leave_graphics();

	if (!f->effect)
		obs_log(LOG_ERROR, "[blur] failed to load effect '%s': %s", path ? path : "(null)",
			errors ? errors : "(unknown)");

	bfree(errors);
	bfree(path);
}

static void *blur_create(obs_data_t *settings, obs_source_t *context)
{
	struct blur_filter *f = bzalloc(sizeof(struct blur_filter));
	f->context = context;
	blur_load_effect(f);
	blur_update(f, settings);
	return f;
}

static void destroy_texrender(gs_texrender_t *t)
{
	if (t)
		gs_texrender_destroy(t);
}

static void blur_destroy(void *data)
{
	struct blur_filter *f = data;
	obs_enter_graphics();
	if (f->effect)
		gs_effect_destroy(f->effect);
	destroy_texrender(f->src);
	destroy_texrender(f->proc);
	destroy_texrender(f->mask);
	destroy_texrender(f->maskB);
	destroy_texrender(f->ppA);
	destroy_texrender(f->ppB);
	obs_leave_graphics();
	bfree(f);
}

/* ------------------------------------------------------------------ */
/* Render pipeline                                                     */
/* ------------------------------------------------------------------ */

static void set_common(struct blur_filter *f, uint32_t w, uint32_t h)
{
	struct vec2 v;
	if (f->p_texel) {
		vec2_set(&v, w ? 1.0f / (float)w : 0.0f, h ? 1.0f / (float)h : 0.0f);
		gs_effect_set_vec2(f->p_texel, &v);
	}
	if (f->p_uv_size) {
		vec2_set(&v, (float)w, (float)h);
		gs_effect_set_vec2(f->p_uv_size, &v);
	}
	if (f->p_proc_size) {
		vec2_set(&v, f->size_x, f->size_y);
		gs_effect_set_vec2(f->p_proc_size, &v);
	}
	if (f->p_angle)
		gs_effect_set_float(f->p_angle, f->angle);
	if (f->p_blend)
		gs_effect_set_float(f->p_blend, f->blend);
	if (f->p_cell_sample)
		gs_effect_set_float(f->p_cell_sample, (float)f->cell_sample);
	if (f->p_crystal_jitter)
		gs_effect_set_float(f->p_crystal_jitter, f->crystal_jitter);
	if (f->p_dot_bg_mode)
		gs_effect_set_float(f->p_dot_bg_mode, (float)f->dot_bg_mode);
	if (f->p_dot_contrast)
		gs_effect_set_float(f->p_dot_contrast, f->dot_contrast);
	if (f->p_dot_bg_color)
		gs_effect_set_vec4(f->p_dot_bg_color, &f->dot_bg_color);

	if (f->p_color_enable)
		gs_effect_set_float(f->p_color_enable, f->color_enable);
	if (f->p_brightness)
		gs_effect_set_float(f->p_brightness, f->brightness);
	if (f->p_contrast)
		gs_effect_set_float(f->p_contrast, f->contrast);
	if (f->p_saturation)
		gs_effect_set_float(f->p_saturation, f->saturation);
	if (f->p_hue)
		gs_effect_set_float(f->p_hue, f->hue);
	if (f->p_gamma)
		gs_effect_set_float(f->p_gamma, f->gamma);
}

/* Run one full-screen technique from `src` into `dst` at w*h. */
static gs_texture_t *run_tech(struct blur_filter *f, gs_texrender_t *dst, gs_texture_t *src, uint32_t w, uint32_t h,
			      const char *tech)
{
	if (!src || !dst)
		return NULL;

	gs_texrender_reset(dst);
	if (!gs_texrender_begin(dst, w, h))
		return NULL;

	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
	gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);

	set_common(f, w, h);
	if (f->p_image)
		gs_effect_set_texture(f->p_image, src);

	gs_blend_state_push();
	gs_reset_blend_state();
	gs_enable_blending(false);
	while (gs_effect_loop(f->effect, tech))
		gs_draw_sprite(src, 0, w, h);
	gs_blend_state_pop();

	gs_texrender_end(dst);
	return gs_texrender_get_texture(dst);
}

/* Progressive box-mip downscale (proper averaging) to a level a little coarser
 * than the target, then a continuous separable gaussian to the exact radius.
 * Anisotropic: bpx/bpy are the X/Y radii in full-image px. Ping-pongs ppA/ppB.
 * Sampler Clamp => edges extend (no dark/grey halo at the frame border). */
static gs_texture_t *blur_mip_gaussian(struct blur_filter *f, gs_texture_t *src, uint32_t sw, uint32_t sh, float bpx,
				       float bpy, uint32_t fullW, uint32_t fullH)
{
	float bx = bpx > 1.0f ? bpx : 1.0f;
	float by = bpy > 1.0f ? bpy : 1.0f;
	uint32_t tw = (uint32_t)(6.0f * (float)fullW / bx);
	uint32_t th = (uint32_t)(6.0f * (float)fullH / by);

	gs_texture_t *cur = src;
	uint32_t w = sw, h = sh;
	gs_texrender_t *pp[2] = {f->ppA, f->ppB};
	int t = 0, guard = 0;
	while ((w > tw || h > th) && w > 2 && h > 2 && guard < 16) {
		uint32_t nw = (w + 1) / 2, nh = (h + 1) / 2;
		gs_texture_t *d = run_tech(f, pp[t], cur, nw, nh, "Passthrough");
		if (!d)
			return cur;
		cur = d;
		w = nw;
		h = nh;
		t ^= 1;
		guard++;
	}

	float texX = bx * (float)w / (float)fullW;
	float texY = by * (float)h / (float)fullH;
	struct vec2 dir;

	if (texX > 0.05f) {
		vec2_set(&dir, 1.0f, 0.0f);
		if (f->p_blur_dir)
			gs_effect_set_vec2(f->p_blur_dir, &dir);
		if (f->p_blur_texels)
			gs_effect_set_float(f->p_blur_texels, texX);
		gs_texture_t *gh = run_tech(f, pp[t], cur, w, h, "BlurGauss");
		if (gh) {
			cur = gh;
			t ^= 1;
		}
	}
	if (texY > 0.05f) {
		vec2_set(&dir, 0.0f, 1.0f);
		if (f->p_blur_dir)
			gs_effect_set_vec2(f->p_blur_dir, &dir);
		if (f->p_blur_texels)
			gs_effect_set_float(f->p_blur_texels, texY);
		gs_texture_t *gv = run_tech(f, pp[t], cur, w, h, "BlurGauss");
		if (gv) {
			cur = gv;
			t ^= 1;
		}
	}
	return cur;
}

/* Capture the filter target (original) into f->src via the OBS filter path. */
static gs_texture_t *capture_src(struct blur_filter *f, uint32_t cx, uint32_t cy)
{
	gs_texrender_reset(f->src);
	if (!gs_texrender_begin(f->src, cx, cy))
		return NULL;

	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
	gs_ortho(0.0f, (float)cx, 0.0f, (float)cy, -100.0f, 100.0f);

	if (!obs_source_process_filter_begin(f->context, GS_RGBA, OBS_NO_DIRECT_RENDERING)) {
		gs_texrender_end(f->src);
		return NULL;
	}
	obs_source_process_filter_tech_end(f->context, f->effect, cx, cy, "Passthrough");
	gs_texrender_end(f->src);
	return gs_texrender_get_texture(f->src);
}

/* Apply the selected effect to `src`, leaving the result in f->proc. */
static gs_texture_t *process_effect(struct blur_filter *f, gs_texture_t *src, uint32_t cx, uint32_t cy)
{
	switch (f->effect_type) {
	case BLUR_TYPE_GAUSS: {
		gs_texture_t *blurred = blur_mip_gaussian(f, src, cx, cy, f->size_x, f->size_y, cx, cy);
		/* Copy out of the ping-pong so ppA/ppB are free for the mask blur. */
		return run_tech(f, f->proc, blurred, cx, cy, "Passthrough");
	}
	case BLUR_TYPE_MOTION: {
		struct vec2 dir;
		vec2_set(&dir, cosf(f->angle), sinf(f->angle));
		if (f->p_blur_dir)
			gs_effect_set_vec2(f->p_blur_dir, &dir);
		return run_tech(f, f->proc, src, cx, cy, "BlurMotion");
	}
	case BLUR_TYPE_MOSAIC_SQ:
		return run_tech(f, f->proc, src, cx, cy, "MosaicSquare");
	case BLUR_TYPE_MOSAIC_TRI:
		return run_tech(f, f->proc, src, cx, cy, "MosaicTri");
	case BLUR_TYPE_MOSAIC_HEX:
		return run_tech(f, f->proc, src, cx, cy, "MosaicHex");
	case BLUR_TYPE_CRYSTAL:
		return run_tech(f, f->proc, src, cx, cy, "Crystallize");
	case BLUR_TYPE_DOT:
		return run_tech(f, f->proc, src, cx, cy, "Dot");
	default:
		return run_tech(f, f->proc, src, cx, cy, "Passthrough");
	}
}

/* Build the mask (and blur it if requested). Returns the mask texture or NULL. */
static gs_texture_t *build_mask(struct blur_filter *f, gs_texture_t *src, uint32_t cx, uint32_t cy)
{
	if (f->p_mask_base)
		gs_effect_set_float(f->p_mask_base, f->mask_invert_base ? 0.0f : 1.0f);
	if (f->p_mask_objs)
		gs_effect_set_val(f->p_mask_objs, f->mask_objs, sizeof(f->mask_objs));
	if (f->p_mask_meta)
		gs_effect_set_val(f->p_mask_meta, f->mask_meta, sizeof(f->mask_meta));

	gs_texture_t *m = run_tech(f, f->mask, src, cx, cy, "MaskBuild");
	if (!m)
		return NULL;

	if (f->mask_blur > 0.5f) {
		gs_texture_t *blurred = blur_mip_gaussian(f, m, cx, cy, f->mask_blur, f->mask_blur, cx, cy);
		/* Land the result in maskB so it survives later ping-pong use. */
		m = run_tech(f, f->maskB, blurred, cx, cy, "Passthrough");
	}
	return m;
}

static void blur_video_render(void *data, gs_effect_t *unused)
{
	UNUSED_PARAMETER(unused);
	struct blur_filter *f = data;

	obs_source_t *target = obs_filter_get_target(f->context);
	obs_source_t *parent = obs_filter_get_parent(f->context);
	if (!f->effect || !target || !parent) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	uint32_t cx = obs_source_get_base_width(target);
	uint32_t cy = obs_source_get_base_height(target);
	if (!cx || !cy) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	/* ---- Capture original ---- */
	gs_texture_t *src_tex = capture_src(f, cx, cy);
	if (!src_tex) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	/* ---- Process ---- */
	gs_texture_t *proc_tex = process_effect(f, src_tex, cx, cy);
	if (!proc_tex) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	/* ---- Mask (optional) ---- */
	gs_texture_t *mask_tex = NULL;
	if (f->mask_enable)
		mask_tex = build_mask(f, src_tex, cx, cy);

	/* ---- Composite to screen (direct draw, like the VHS filter) ---- */
	if (f->p_orig_tex)
		gs_effect_set_texture(f->p_orig_tex, src_tex);
	if (f->p_mask_tex)
		gs_effect_set_texture(f->p_mask_tex, mask_tex ? mask_tex : src_tex);
	if (f->p_use_mask)
		gs_effect_set_float(f->p_use_mask, mask_tex ? 1.0f : 0.0f);

	const char *tech = f->mask_show ? "MaskView" : "Composite";

	set_common(f, cx, cy);
	if (f->p_image)
		gs_effect_set_texture(f->p_image, proc_tex);

	gs_blend_state_push();
	gs_reset_blend_state();
	gs_enable_blending(false);
	while (gs_effect_loop(f->effect, tech))
		gs_draw_sprite(proc_tex, 0, cx, cy);
	gs_blend_state_pop();
}

/* ------------------------------------------------------------------ */

void blur_filter_register(void)
{
	struct obs_source_info info = {0};
	info.id = "toritan_blur_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = blur_get_name;
	info.create = blur_create;
	info.destroy = blur_destroy;
	info.update = blur_update;
	info.video_render = blur_video_render;
	info.get_properties = blur_get_properties;
	info.get_defaults = blur_get_defaults;

	obs_register_source(&info);
}
