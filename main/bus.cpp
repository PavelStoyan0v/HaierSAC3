#include "config.hpp"
#include "runtime.hpp"
#include <atomic>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

namespace {
constexpr uart_port_t port = UART_NUM_1;
std::atomic<bool> online{false}, enabled{false};
std::atomic<bool> maintenance{false}, maintenance_ready{false};
std::atomic<bool> maintenance_owned{false};
std::atomic<uint32_t> cancel_epoch{0};
QueueHandle_t commands;
QueueHandle_t uart_events;
SemaphoreHandle_t view_mutex;
TaskHandle_t worker_handle=nullptr;
View view;
BusTrace trace;
size_t trace_head=0;
size_t event_head=0;
haier::Time now_ms() { return esp_timer_get_time() / 1000; }

class UARTTransport final : public haier::Transport {
    esp_timer_handle_t deadline_ = nullptr;
    mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    bool isolated_ = false, driving_ = false;
    haier::Time expires_ = 0;
    static void timeout(void *context) { static_cast<UARTTransport *>(context)->release(); }
    void release() {
        portENTER_CRITICAL(&mux_);
        // Disconnect TX first: a late software write cannot drive the rejoined bus.
        gpio_set_direction(gpio_num_t(board::tx), GPIO_MODE_INPUT);
        if (board::de >= 0) gpio_set_level(gpio_num_t(board::de), !board::de_transmit);
        gpio_set_level(gpio_num_t(board::relay), !board::relay_isolate);
        isolated_ = driving_ = false;
        portEXIT_CRITICAL(&mux_);
    }
public:
    void init() {
        gpio_set_level(gpio_num_t(board::relay), !board::relay_isolate);
        ESP_ERROR_CHECK(gpio_set_direction(gpio_num_t(board::relay), GPIO_MODE_OUTPUT));
        if (board::de >= 0) {
            gpio_set_level(gpio_num_t(board::de), !board::de_transmit);
            ESP_ERROR_CHECK(gpio_set_direction(gpio_num_t(board::de), GPIO_MODE_OUTPUT));
        }
        uart_config_t cfg{};
        cfg.baud_rate = 9600; cfg.data_bits = UART_DATA_8_BITS; cfg.parity = UART_PARITY_EVEN;
        cfg.stop_bits = UART_STOP_BITS_1; cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE; cfg.source_clk = UART_SCLK_DEFAULT;
        ESP_ERROR_CHECK(uart_param_config(port, &cfg));
        ESP_ERROR_CHECK(uart_set_pin(port, board::tx, board::rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
        ESP_ERROR_CHECK(uart_driver_install(port, 2048, 0, 32, &uart_events, 0));
        // Observe each byte promptly; default FIFO thresholds can conceal an
        // in-flight remote request while the software believes the bus is idle.
        ESP_ERROR_CHECK(uart_set_rx_full_threshold(port, 1));
        ESP_ERROR_CHECK(uart_set_rx_timeout(port, 4));
        release();
        esp_timer_create_args_t args{};
        args.callback = timeout; args.arg = this; args.name = "remote_guard";
        ESP_ERROR_CHECK(esp_timer_create(&args, &deadline_));
    }
    bool isolate(haier::Time max_ms) override {
        esp_timer_stop(deadline_);
        expires_ = now_ms() + max_ms;
        // Arm the independent timer before disconnecting the remote.
        if (esp_timer_start_once(deadline_, max_ms * 1000) != ESP_OK) return false;
        portENTER_CRITICAL(&mux_);
        if (now_ms() >= expires_) {
            portEXIT_CRITICAL(&mux_);
            esp_timer_stop(deadline_);
            return false;
        }
        gpio_set_level(gpio_num_t(board::relay), board::relay_isolate);
        isolated_ = true;
        portEXIT_CRITICAL(&mux_);
        return true;
    }
    void reconnect() override { release(); esp_timer_stop(deadline_); }
    bool isolated() const override {
        portENTER_CRITICAL(&mux_); const bool result = isolated_; portEXIT_CRITICAL(&mux_); return result;
    }
    void clear_rx() override { uart_flush_input(port); }
    bool transmit(const haier::Frame &f) override {
        // All supported commands fit in the hardware FIFO; never enqueue a late TX.
        if (f.size > 32) return false;
        uart_set_pin(port, board::tx, board::rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        portENTER_CRITICAL(&mux_);
        const bool allowed = isolated_ && now_ms() + 100 < expires_;
        int n = 0;
        if (allowed) {
            if (board::de >= 0) gpio_set_level(gpio_num_t(board::de), board::de_transmit);
            n = uart_tx_chars(port, reinterpret_cast<const char *>(f.data.data()), f.size);
            driving_ = n > 0;
        } else gpio_set_direction(gpio_num_t(board::tx), GPIO_MODE_INPUT);
        portEXIT_CRITICAL(&mux_);
        return n == int(f.size);
    }
    void service() {
        portENTER_CRITICAL(&mux_); const bool driving = driving_; portEXIT_CRITICAL(&mux_);
        if (driving && uart_wait_tx_done(port, 0) == ESP_OK) {
            portENTER_CRITICAL(&mux_);
            if (board::de >= 0) gpio_set_level(gpio_num_t(board::de), !board::de_transmit);
            driving_ = false;
            portEXIT_CRITICAL(&mux_);
        }
    }
} transport;

void worker(void *) {
    transport.init();
    haier::Engine engine(transport, board::protocol());
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
    uint8_t bytes[256]; haier::Time last_report = 0; uint32_t last_epoch = cancel_epoch.load();
    auto last_phase = engine.phase(); auto last_result = engine.diagnostics().result;
    for (;;) {
        if (last_epoch != cancel_epoch.load()) {
            engine.set_connected(false); last_epoch = cancel_epoch.load();
        }
        const bool paused = maintenance.load();
        engine.set_connected(online.load() && !paused); engine.set_enabled(enabled.load() && !paused);
        if (paused) {
            xQueueReset(commands);
            engine.tick(now_ms());
            // Only the bus task touches the relay/UART. Acknowledge before OTA
            // can erase flash, when cache stalls could delay normal task work.
            transport.reconnect();
            maintenance_ready = true;
        } else maintenance_ready = false;
        haier::Command command;
        while (xQueueReceive(commands, &command, 0) == pdTRUE) {
            if (now_ms() - command.queued < 10000 && !engine.submit(command.kind, command.value, now_ms()))
                ESP_LOGW("haier", "Command rejected by bus state");
        }
        transport.service();
        const int n = uart_read_bytes(port, bytes, sizeof(bytes), pdMS_TO_TICKS(2));
        const auto now = now_ms();
        xSemaphoreTake(view_mutex, portMAX_DELAY);
        uart_event_t event;
        // Coarse passive pin sampling: evidence of activity even when the UART
        // cannot decode it. Counts are samples, not edge or byte counts.
        if (gpio_get_level(gpio_num_t(board::rx))) ++trace.rx_high_samples;
        else ++trace.rx_low_samples;
        while (xQueueReceive(uart_events, &event, 0)==pdTRUE) {
            if (event.type==UART_PARITY_ERR) ++trace.parity_errors;
            else if (event.type==UART_FRAME_ERR) ++trace.framing_errors;
            else if (event.type==UART_FIFO_OVF || event.type==UART_BUFFER_FULL) ++trace.overflows;
        }
        if (n>0) trace.rx_bytes+=n;
        for (int i=0;i<n;++i) {
            trace.bytes[trace_head]=bytes[i]; trace.times[trace_head]=uint32_t(now);
            trace_head=(trace_head+1)%BusTrace::capacity;
            if (trace.size<BusTrace::capacity) ++trace.size;
        }
        xSemaphoreGive(view_mutex);
        for (int i = 0; i < n; ++i) engine.feed(bytes[i], now);
        size_t buffered = 0; uart_get_buffered_data_len(port, &buffered);
        if (!buffered) engine.tick(now); // never isolate with buffered unread traffic
        if (engine.phase() != last_phase || engine.diagnostics().result != last_result) {
            last_phase = engine.phase(); last_result = engine.diagnostics().result;
            ESP_LOGI("haier", "phase=%u result=%u",unsigned(last_phase),unsigned(last_result));
            const auto &d=engine.diagnostics();
            xSemaphoreTake(view_mutex, portMAX_DELAY);
            trace.events[event_head]={uint32_t(now),uint8_t(last_phase),uint8_t(last_result),d.sent,d.confirmed,d.failed};
            event_head=(event_head+1)%32;
            if (trace.event_count<32) ++trace.event_count;
            xSemaphoreGive(view_mutex);
        }
        if (now - last_report >= 100) {
            View next{engine.snapshot(), engine.diagnostics(), engine.phase(), now,
                engine.crc_errors(), engine.heat_target(), engine.cool_target(), engine.writable(now), enabled.load(), online.load()};
            xSemaphoreTake(view_mutex, portMAX_DELAY); view = next; trace.valid_frames=engine.valid_frames(); trace.ignored_frames=engine.ignored_frames(); xSemaphoreGive(view_mutex);
            last_report = now;
        }
        esp_task_wdt_reset();
        vTaskDelay(1);
    }
}
} // namespace
void bus_start() {
    nvs_handle_t handle; uint8_t armed = 0;
    if (nvs_open("haier", NVS_READONLY, &handle) == ESP_OK) { nvs_get_u8(handle, "writes", &armed); nvs_close(handle); }
    enabled = armed == 1;
    commands = xQueueCreate(8, sizeof(haier::Command)); view_mutex = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(commands && view_mutex ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(worker, "haier_bus", 6144, nullptr, 8, &worker_handle) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
size_t bus_stack_free_bytes() { return worker_handle?uxTaskGetStackHighWaterMark(worker_handle):0; }
View bus_view() { xSemaphoreTake(view_mutex, portMAX_DELAY); View v = view; xSemaphoreGive(view_mutex); return v; }
void bus_trace(BusTrace &out) {
    xSemaphoreTake(view_mutex, portMAX_DELAY);
    out.view=view; out.rx_bytes=trace.rx_bytes; out.parity_errors=trace.parity_errors;
    out.framing_errors=trace.framing_errors; out.overflows=trace.overflows;
    out.valid_frames=trace.valid_frames; out.size=trace.size;
    out.ignored_frames=trace.ignored_frames; out.event_count=trace.event_count;
    out.rx_high_samples=trace.rx_high_samples; out.rx_low_samples=trace.rx_low_samples;
    const size_t event_first=(event_head+32-trace.event_count)%32;
    for (size_t i=0;i<trace.event_count;++i) out.events[i]=trace.events[(event_first+i)%32];
    const size_t first=(trace_head+BusTrace::capacity-trace.size)%BusTrace::capacity;
    for (size_t i=0;i<trace.size;++i) {
        const size_t index=(first+i)%BusTrace::capacity;
        out.bytes[i]=trace.bytes[index]; out.times[i]=trace.times[index];
    }
    xSemaphoreGive(view_mutex);
}
bool bus_command(haier::Kind kind, int16_t value) {
    const View v = bus_view();
    if (maintenance || !v.writable || v.phase == haier::Phase::Confirming || !online || !enabled) return false;
    const haier::Command c{kind, value, now_ms()}; return xQueueSend(commands, &c, 0) == pdTRUE;
}
void bus_online(bool value) {
    if (!value && online.exchange(value)) ++cancel_epoch;
    else online = value;
    if (!value && commands) xQueueReset(commands);
}
bool bus_writes_enabled() { return enabled.load(); }
void bus_maintenance(bool value) {
    if (value) maintenance_ready=false; // require a fresh worker acknowledgement for each lease
    maintenance = value;
    if (value) { ++cancel_epoch; if (commands) xQueueReset(commands); }
}
bool bus_maintenance_ready() { return maintenance.load() && maintenance_ready.load(); }
bool bus_begin_maintenance() {
    bool expected=false;
    if (!maintenance_owned.compare_exchange_strong(expected,true)) return false;
    bus_maintenance(true);
    for (int i=0;i<200 && !bus_maintenance_ready();++i) vTaskDelay(pdMS_TO_TICKS(10));
    if (bus_maintenance_ready()) return true;
    bus_end_maintenance(); return false;
}
void bus_end_maintenance() { bus_maintenance(false); maintenance_owned=false; }
void bus_enable(bool value) {
    nvs_handle_t handle;
    ESP_ERROR_CHECK(nvs_open("haier", NVS_READWRITE, &handle));
    ESP_ERROR_CHECK(nvs_set_u8(handle, "writes", value)); ESP_ERROR_CHECK(nvs_commit(handle)); nvs_close(handle);
    enabled = value;
    if (!value) { ++cancel_epoch; if (commands) xQueueReset(commands); }
}
