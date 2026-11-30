/* xtest.h — XTestFakeKeyEvent 透明转发
 * 影子 libXtst.so.6 遮蔽了系统库, 必须把 WindTerm 唯一从 libXtst
 * 导入的 XTestFakeKeyEvent 按绝对路径 dlopen 转发回真库, "发送按键"无损。
 */
#ifndef WT_XTEST_H
#define WT_XTEST_H

#ifdef __cplusplus
extern "C" {
#endif

int wt_xtest_fake(void *display, unsigned keycode,
                  int is_press, unsigned long delay);

#ifdef __cplusplus
}
#endif

#endif /* WT_XTEST_H */
