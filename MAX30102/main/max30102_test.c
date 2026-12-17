
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "esp_timer.h" // Thêm thư viện đếm thời gian
#include "i2cdev.h"
#include "max30102.h"

// ================= 1. CẤU HÌNH PHẦN CỨNG & THUẬT TOÁN =================
#define I2C_PORT        I2C_NUM_0
#define I2C_SDA_PIN     8
#define I2C_SCL_PIN     9
#define OLED_ADDR       0x3C

#define SAMPLE_RATE     400          
#define WINDOW_SIZE     2048         
#define SHIFT_SIZE      400          
#define DWT_LEVEL       6            
#define FINGER_THRESHOLD 50000 

enum { STATE_NO_FINGER, STATE_WAITING, STATE_MEASURING };

static float buffer_red[WINDOW_SIZE];
static float buffer_ir[WINDOW_SIZE];
static float approx_buf[WINDOW_SIZE];
static float detail_buf[WINDOW_SIZE];
static float current_signal[WINDOW_SIZE];

// ================= 2. DRIVER OLED (MỞ RỘNG FONT ASCII) =================
const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // Space
    {0x00,0x00,0x2f,0x00,0x00}, // !
    {0x00,0x07,0x00,0x07,0x00}, // "
    {0x14,0x7f,0x14,0x7f,0x14}, // #
    {0x24,0x2a,0x7f,0x2a,0x12}, // $
    {0x23,0x13,0x08,0x64,0x62}, // %
    {0x36,0x49,0x55,0x22,0x50}, // &
    {0x00,0x05,0x03,0x00,0x00}, // '
    {0x00,0x1c,0x22,0x41,0x00}, // (
    {0x00,0x41,0x22,0x1c,0x00}, // )
    {0x14,0x08,0x3E,0x08,0x14}, // *
    {0x08,0x08,0x3E,0x08,0x08}, // +
    {0x00,0x00,0x50,0x30,0x00}, // ,
    {0x10,0x10,0x10,0x10,0x10}, // -
    {0x00,0x60,0x60,0x00,0x00}, // .
    {0x20,0x10,0x08,0x04,0x02}, // /
    {0x3E,0x51,0x49,0x45,0x3E}, // 0
    {0x00,0x42,0x7F,0x40,0x00}, // 1
    {0x42,0x61,0x51,0x49,0x46}, // 2
    {0x21,0x41,0x45,0x4B,0x31}, // 3
    {0x18,0x14,0x12,0x7F,0x10}, // 4
    {0x27,0x45,0x45,0x45,0x39}, // 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 6
    {0x01,0x71,0x09,0x05,0x03}, // 7
    {0x36,0x49,0x49,0x49,0x36}, // 8
    {0x06,0x49,0x49,0x29,0x1E}, // 9
    {0x00,0x36,0x36,0x00,0x00}, // :
    {0x00,0x56,0x36,0x00,0x00}, // ;
    {0x08,0x14,0x22,0x41,0x00}, // <
    {0x14,0x14,0x14,0x14,0x14}, // =
    {0x00,0x41,0x22,0x14,0x08}, // >
    {0x02,0x01,0x51,0x09,0x06}, // ?
    {0x32,0x49,0x79,0x41,0x3E}, // @
    {0x7E,0x11,0x11,0x11,0x7E}, // A
    {0x7F,0x49,0x49,0x49,0x36}, // B
    {0x3E,0x41,0x41,0x41,0x22}, // C
    {0x7F,0x41,0x41,0x22,0x1C}, // D
    {0x7F,0x49,0x49,0x49,0x41}, // E
    {0x7F,0x09,0x09,0x09,0x01}, // F
    {0x3E,0x41,0x49,0x49,0x7A}, // G
    {0x7F,0x08,0x08,0x08,0x7F}, // H
    {0x00,0x41,0x7F,0x41,0x00}, // I
    {0x20,0x40,0x41,0x3F,0x01}, // J
    {0x7F,0x08,0x14,0x22,0x41}, // K
    {0x7F,0x40,0x40,0x40,0x40}, // L
    {0x7F,0x02,0x0C,0x02,0x7F}, // M
    {0x7F,0x04,0x08,0x10,0x7F}, // N
    {0x3E,0x41,0x41,0x41,0x3E}, // O
    {0x7F,0x09,0x09,0x09,0x06}, // P
    {0x3E,0x41,0x51,0x21,0x5E}, // Q
    {0x7F,0x09,0x19,0x29,0x46}, // R
    {0x46,0x49,0x49,0x49,0x31}, // S
    {0x01,0x01,0x7F,0x01,0x01}, // T
    {0x3F,0x40,0x40,0x40,0x3F}, // U
    {0x1F,0x20,0x40,0x20,0x1F}, // V
    {0x3F,0x40,0x38,0x40,0x3F}, // W
    {0x63,0x14,0x08,0x14,0x63}, // X
    {0x07,0x08,0x70,0x08,0x07}, // Y
    {0x61,0x51,0x49,0x45,0x43}  // Z
};

void oled_cmd(uint8_t cmd) {
    uint8_t data[2] = {0x00, cmd};
    i2c_master_write_to_device(I2C_PORT, OLED_ADDR, data, 2, 100 / portTICK_PERIOD_MS);
}
void oled_data(uint8_t d) {
    uint8_t data[2] = {0x40, d};
    i2c_master_write_to_device(I2C_PORT, OLED_ADDR, data, 2, 100 / portTICK_PERIOD_MS);
}
void oled_init() {
    uint8_t init_cmds[] = {0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xAF};
    for(int i=0; i<sizeof(init_cmds); i++) oled_cmd(init_cmds[i]);
}
void oled_clear() {
    for(uint8_t p=0; p<8; p++) {
        oled_cmd(0xB0 + p); oled_cmd(0x00); oled_cmd(0x10);
        for(uint8_t c=0; c<128; c++) oled_data(0x00);
    }
}
void oled_print_char(uint8_t x, uint8_t page, char c) {
    if(c < 32 || c > 90) c = 32; 
    oled_cmd(0xB0 + page); oled_cmd(0x00 + (x & 0x0F)); oled_cmd(0x10 + ((x >> 4) & 0x0F));
    for(int i=0; i<5; i++) oled_data(font5x7[c - 32][i]);
    oled_data(0x00); 
}
void oled_print_string(uint8_t x, uint8_t page, const char *str) {
    for(int i=0; i<strlen(str); i++) oled_print_char(x + (i*6), page, str[i]);
}
void oled_print_number(uint8_t x, uint8_t page, int num) {
    char str[10]; sprintf(str, "%d", num);
    oled_print_string(x, page, str);
}

// ================= 3. THUẬT TOÁN WAVELET =================
const float db4_h[8] = {-0.010597, 0.032883, 0.030841, -0.187034, -0.027983, 0.630880, 0.714846, 0.230377}; 
const float db4_g[8] = {-0.230377, 0.714846, -0.630880, -0.027983, 0.187034, 0.030841, -0.032883, -0.010597}; 

void dwt_1d(float *input, int input_len, float *approx, float *detail) {
    int out_len = input_len / 2;
    for (int i = 0; i < out_len; i++) {
        approx[i] = 0; detail[i] = 0;
        for (int j = 0; j < 8; j++) {
            int idx = (2 * i + j) % input_len; 
            approx[i] += input[idx] * db4_h[j];
            detail[i] += input[idx] * db4_g[j];
        }
    }
}

void process_ppg_data(float *out_bpm, float *out_spo2) {
    int current_len = WINDOW_SIZE;
    memcpy(current_signal, buffer_ir, sizeof(float) * WINDOW_SIZE);

    for (int lvl = 0; lvl < DWT_LEVEL; lvl++) {
        dwt_1d(current_signal, current_len, approx_buf, detail_buf);
        current_len /= 2;
        memcpy(current_signal, approx_buf, sizeof(float) * current_len);
    }
    
    int peak_count = 0;
    float threshold = 0;
    for(int i=0; i<current_len; i++) threshold += fabs(detail_buf[i]);
    threshold = (threshold / current_len) * 1.2;

    for (int i = 1; i < current_len - 1; i++) {
        if (detail_buf[i] > detail_buf[i-1] && detail_buf[i] > detail_buf[i+1] && detail_buf[i] > threshold) {
            peak_count++; i++; 
        }
    }

    *out_bpm = ((float)peak_count / ((float)WINDOW_SIZE / SAMPLE_RATE)) * 60.0;

    float ac_red = 0, dc_red = 0, ac_ir = 0, dc_ir = 0;
    float min_red = buffer_red[0], max_red = buffer_red[0];
    float min_ir = buffer_ir[0], max_ir = buffer_ir[0];

    for(int i=0; i<WINDOW_SIZE; i++) {
        dc_red += buffer_red[i]; dc_ir += buffer_ir[i];
        if(buffer_red[i] > max_red) max_red = buffer_red[i];
        if(buffer_red[i] < min_red) min_red = buffer_red[i];
        if(buffer_ir[i] > max_ir) max_ir = buffer_ir[i];
        if(buffer_ir[i] < min_ir) min_ir = buffer_ir[i];
    }
    dc_red /= WINDOW_SIZE; dc_ir /= WINDOW_SIZE;
    ac_red = max_red - min_red; ac_ir = max_ir - min_ir;

    float R = (ac_red / dc_red) / (ac_ir / dc_ir);
    *out_spo2 = 104.0 - 17.0 * R; 
}

// ================= 4. TASK CHÍNH =================
void ppg_task(void *pvParam) {
    i2c_dev_t dev;
    struct max30102_record record;
    memset(&dev, 0, sizeof(i2c_dev_t));
    memset(&record, 0, sizeof(struct max30102_record));

    ESP_ERROR_CHECK(max30102_initDesc(&dev, I2C_PORT, I2C_SDA_PIN, I2C_SCL_PIN));
    max30102_init(0x1F, 4, 2, SAMPLE_RATE, 411, 16384, &record, &dev); 

    oled_init();
    oled_clear();

    int idx = 0;
    float bpm = 0, spo2 = 0;
    int current_state = -1; 

    // In dòng Header duy nhất cho file CSV
    printf("Time_ms,Raw_Red,Raw_IR\n");

    while(1) {
        max30102_check(&record, &dev);
        while (max30102_available(&record)) {
            
            uint32_t raw_red = max30102_getFIFORed(&record);
            uint32_t raw_ir  = max30102_getFIFOIR(&record);
            max30102_nextSample(&record);

            // --- 1. GHI DỮ LIỆU THÔ RA COOLTERM ---
            uint32_t time_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
            printf("%lu,%lu,%lu\n", time_ms, raw_red, raw_ir);

            // --- 2. XỬ LÝ TRẠNG THÁI OLED VÀ TÍNH TOÁN ---
            if (raw_ir < FINGER_THRESHOLD) {
                // TRẠNG THÁI: CHƯA ĐẶT TAY
                if (current_state != STATE_NO_FINGER) {
                    oled_clear();
                    oled_print_string(20, 3, "PLACE FINGER");
                    current_state = STATE_NO_FINGER;
                    // Tắt Log để giữ file CSV sạch
                    // ESP_LOGI(TAG, "User removed finger.");
                }
                idx = 0; 
            } 
            else {
                // TRẠNG THÁI: ĐANG CHỜ LẤY ĐỦ MẪU
                if (idx == 0 && current_state != STATE_WAITING) {
                    oled_clear();
                    oled_print_string(40, 3, "WAIT...");
                    current_state = STATE_WAITING;
                }

                // Nạp dữ liệu vào bộ đệm (nhớ lật ngược để tính Wavelet chuẩn)
                buffer_red[idx] = -(float)raw_red;
                buffer_ir[idx]  = -(float)raw_ir;
                idx++;

                // TRẠNG THÁI: ĐÃ ĐỦ DỮ LIỆU -> TÍNH & HIỂN THỊ
                if (idx >= WINDOW_SIZE) {
                    process_ppg_data(&bpm, &spo2);
                    
                    if (current_state != STATE_MEASURING) {
                        oled_clear();
                        oled_print_string(0, 0, "HEART:     BPM");
                        oled_print_string(0, 4, "SPO2 :     %");
                        current_state = STATE_MEASURING;
                    }

                    // Xóa số cũ và in số mới
                    oled_print_string(45, 0, "   "); 
                    oled_print_number(45, 0, (int)bpm);
                    
                    oled_print_string(45, 4, "   ");
                    oled_print_number(45, 4, (int)spo2);

                    // Cửa sổ trượt
                    int remaining = WINDOW_SIZE - SHIFT_SIZE;
                    memmove(buffer_red, &buffer_red[SHIFT_SIZE], remaining * sizeof(float));
                    memmove(buffer_ir, &buffer_ir[SHIFT_SIZE], remaining * sizeof(float));
                    idx = remaining; 
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void) {
    ESP_ERROR_CHECK(i2cdev_init());
    xTaskCreatePinnedToCore(ppg_task, "ppg_dwt_task", 8192, NULL, 5, NULL, 0);
}