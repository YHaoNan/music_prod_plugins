// 状态条布局的共享定义：main.cpp 用它绘制与命中测试，test_pad.cpp 用它算点击坐标
#pragma once

#include <windows.h>

static const int PAD_BAR_H = 22;   // 底部状态条高度
static const int PAD_BTN_W = 18;   // 字号按钮宽
static const int PAD_BTN_H = 16;   // 字号按钮高
static const int PAD_BTN_GAP = 30; // 两个按钮之间留给数值的宽度
static const int PAD_BAR_X0 = 10;  // 左侧文字起点
static const int PAD_LABEL_GAP = 14; // 左侧文字与字号按钮之间的距离
static const int PAD_FONT_MIN = 9;   // 正文字号范围（px）
static const int PAD_FONT_MAX = 48;

// clientBottom 传客户区高度；labelW 是 "LYRICS PAD" 在当前字体下的像素宽
inline void padBarRects(int clientBottom, int labelW, RECT& minus, RECT& plus)
{
    const int x = PAD_BAR_X0 + labelW + PAD_LABEL_GAP;
    const int y = clientBottom - PAD_BAR_H + (PAD_BAR_H - PAD_BTN_H) / 2;
    minus = {x, y, x + PAD_BTN_W, y + PAD_BTN_H};
    plus = {x + PAD_BTN_W + PAD_BTN_GAP, y, x + PAD_BTN_W + PAD_BTN_GAP + PAD_BTN_W, y + PAD_BTN_H};
}
