#pragma once
enum { OV_KEY_UP, OV_KEY_DOWN, OV_KEY_LEFT, OV_KEY_RIGHT, OV_KEY_OK, OV_KEY_BACK };
enum { OV_NONE, OV_FULLSCREEN, OV_VSYNC, OV_QUIT };
bool overlay_open();
void overlay_toggle();
int overlay_input(int key);          // emulation/window thread
void overlay_draw(int ww, int wh);   // presentation thread, GL context current
extern char g_perf_text[128];
// item access for a text-mode menu (Switch: settings before the game starts)
int ov_item_count();
const char* ov_item_label(int i);
const char* ov_item_value(int i);   // "" for actions
const char* ov_item_note(int i);
int ov_item_input(int i, int key, bool* close, bool* armed);   // OV_KEY_LEFT/RIGHT/OK; returns OV_*
