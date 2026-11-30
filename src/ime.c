#include "ime.h"
#include <psp2/ime_dialog.h>
#include <psp2/libime.h>
#include <psp2/sysmodule.h>
#include <string.h>

static SceWChar16 g_title[SCE_IME_DIALOG_MAX_TITLE_LENGTH];
static SceWChar16 g_initial[128];
static SceWChar16 g_buffer[128];
static int g_active;

static void utf8_to_utf16(const char *in, SceWChar16 *out, int cap)
{
    int o = 0;
    const unsigned char *p = (const unsigned char *)in;
    if (!out || cap < 1) return;
    if (!p) { out[0] = 0; return; }
    while (*p && o < cap - 1) {
        unsigned int c = *p++;
        if (c < 0x80) {
            out[o++] = (SceWChar16)c;
        } else if ((c & 0xE0) == 0xC0 && *p) {
            out[o++] = (SceWChar16)(((c & 0x1F) << 6) | (*p++ & 0x3F));
        } else if ((c & 0xF0) == 0xE0 && p[0] && p[1]) {
            out[o++] = (SceWChar16)(((c & 0x0F) << 12)
                                    | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F));
            p += 2;
        } else if ((c & 0xF8) == 0xF0 && p[0] && p[1] && p[2]) {
            out[o++] = '?';
            p += 3;
        } else {
            out[o++] = '?';
        }
    }
    out[o] = 0;
}

static void utf16_to_utf8(const SceWChar16 *in, char *out, size_t cap)
{
    size_t o = 0;
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!in) return;
    while (*in && o + 4 < cap) {
        unsigned int c = *in++;
        if (c < 0x80) {
            out[o++] = (char)c;
        } else if (c < 0x800) {
            out[o++] = (char)(0xC0 | (c >> 6));
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | (c >> 12));
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[o] = 0;
}

int bs_ime_active(void)
{
    return g_active;
}

int bs_ime_open(const char *title, const char *initial)
{
    SceImeDialogParam param;
    int rc;
    sceSysmoduleLoadModule(SCE_SYSMODULE_IME);
    sceImeDialogParamInit(&param);
    utf8_to_utf16(title ? title : "Search", g_title, SCE_IME_DIALOG_MAX_TITLE_LENGTH);
    utf8_to_utf16(initial ? initial : "", g_initial, 128);
    memset(g_buffer, 0, sizeof(g_buffer));
    param.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH;
    param.languagesForced = SCE_TRUE;
    param.type = SCE_IME_TYPE_DEFAULT;
    param.option = 0;
    param.inputMethod = 0;
    param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    param.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;
    param.title = g_title;
    param.maxTextLength = 100;
    param.initialText = g_initial;
    param.inputTextBuffer = g_buffer;
    param.enterLabel = SCE_IME_ENTER_LABEL_SEARCH;
    rc = sceImeDialogInit(&param);
    if (rc < 0) return -1;
    g_active = 1;
    return 0;
}

int bs_ime_poll(char *out, size_t cap)
{
    SceCommonDialogStatus st;
    SceImeDialogResult res;
    if (!g_active) return -1;
    st = sceImeDialogGetStatus();
    if (st == SCE_COMMON_DIALOG_STATUS_RUNNING) return 0;
    if (st == SCE_COMMON_DIALOG_STATUS_FINISHED) {
        memset(&res, 0, sizeof(res));
        sceImeDialogGetResult(&res);
        sceImeDialogTerm();
        g_active = 0;
        if (res.button == SCE_IME_DIALOG_BUTTON_ENTER) {
            utf16_to_utf8(g_buffer, out, cap);
            return 1;
        }
        return -1;
    }
    g_active = 0;
    return -1;
}

void bs_ime_cancel(void)
{
    if (!g_active) return;
    sceImeDialogAbort();
    sceImeDialogTerm();
    g_active = 0;
}
