#include <errno.h>
#include <stdio.h>

#include "test_util.h"

int g_tests_run = 0;
int g_tests_failed = 0;

int rename_calls;
int rename_fail_call;
int rename_fail_all;
int rename_like_fat;

int exists(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }
    fclose(file);
    return 1;
}

int file_store_test_rename(const char *old_path, const char *new_path);
int file_store_test_rename(const char *old_path, const char *new_path) {
    rename_calls++;
    if (rename_fail_all || rename_calls == rename_fail_call) {
        errno = EIO;
        return -1;
    }
    if (rename_like_fat && exists(new_path)) {
        errno = EEXIST;
        return -1;
    }
    return rename(old_path, new_path);
}

void reset_rename(void) {
    rename_calls = 0;
    rename_fail_call = 0;
    rename_fail_all = 0;
    rename_like_fat = 0;
}

void test_json_stream(void);
void test_http_parser(void);
void test_ollama_provider(void);
void test_deepseek_provider(void);
void test_openai_compat(void);
void test_claude_provider(void);
void test_gemini_provider(void);
void test_cloud_provider(void);
void test_http_tls(void);
void test_tls_trust(void);
void test_chat_model(void);
void test_chat_request(void);
void test_chat_settings(void);
void test_chat_layout(void);
void test_ai_config(void);
void test_config_store(void);
void test_conv_store(void);
void test_http_stream(void);
void test_screenshot(void);
void test_wifi_scan(void);
void test_time_sync(void);
void test_mode_menu(void);
void test_usb_disk(void);
void test_bt_hid_keycode(void);
void test_bt_name(void);
void test_text_edit(void);
void test_calc_vars(void);
void test_script(void);

int main(void) {
    test_json_stream();
    test_http_parser();
    test_ollama_provider();
    test_deepseek_provider();
    test_openai_compat();
    test_claude_provider();
    test_gemini_provider();
    test_cloud_provider();
    test_http_tls();
    test_tls_trust();
    test_chat_model();
    test_chat_request();
    test_chat_settings();
    test_chat_layout();
    test_ai_config();
    test_config_store();
    test_conv_store();
    test_http_stream();
    test_screenshot();
    test_wifi_scan();
    test_time_sync();
    test_mode_menu();
    test_usb_disk();
    test_bt_hid_keycode();
    test_bt_name();
    test_text_edit();
    test_calc_vars();
    test_script();

    printf("%d checks, %d failures\n", g_tests_run, g_tests_failed);
    return g_tests_failed == 0 ? 0 : 1;
}
