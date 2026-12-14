#include <stdint.h>
#include <stdbool.h>

// 1.定义按键的3个状态（枚举本质上是整数常量）

typedef enum {
    BTN_STATE_IDLE = 0, // 空闲状态(未按下)
    BTN_STATE_DEBOUNCE, // 消抖确认中(刚检测到按下，等20ms确认不是干扰抖动)
    BTN_STATE_PRESSED   // 确认已按下(持续计时，判断短按还是长按)
} BtnState_t;

// 2.定义回调函数指针类型（对应前端的（）=>void）
// 读法：BtnCallback_t是一个指向“无参数、无返回值函数”的指针类型
typedef void (*BtnCallback_t)(void);

// 3.前向声明结构体，供状态处理函数指针引用本身
typedef struct Button Button_t;

// 4.定义状态处理函数指针类型（每个状态对应一个独立的处理函数）
typedef void (*Statehandler_t)(Button_t *btn, bool is_pin_low, uint32_t now_ms);

// 5.定义按键对象结构体(把数据 + 状态处理器 + 事件回调全封装在一起)
struct Button {
    const char *name;               // 按键名称（如”PowerBtn“）
    BtnState_t state;               // 当前所在状态
    Statehandler_t current_handler; //[核心]指向当前状态对应的处理函数
    uint32_t press_start_ms;        // 按下时的时间戳(毫秒)
    bool long_press_triggered;      // 防止长按期间重复触发的标志位

    // 对外暴露的事件回调（类似React的onClick / onLongPress）

    BtnCallback_t on_short_press;
    BtnCallback_t on_long_press;
}

// 初始化与周期轮询接口
void btn_init(Button_t *btn, const char *name, BtnCallback_t on_short, BtnCallback_t on_short,
              BtnCallback_t on_long);
void btn_tick(Button_t *btn, bool is_pin_low, uint32_t now_ms);
