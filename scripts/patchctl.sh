#!/usr/bin/env bash
# =========================================================================
# patchctl.sh — windterm-patch-kit 部署管理
#
# 用法:
#   patchctl.sh install   --home <WindTerm_2.7.0> [--lib <libXtst.so.6>]
#   patchctl.sh uninstall --home <WindTerm_2.7.0>
#   patchctl.sh status    --home <WindTerm_2.7.0>
#
# install 把合并补丁影子库复制为 <home>/lib/libXtst.so.6(零文件修改, 仅新增);
# 删除该文件即卸载。脚本只覆盖/删除经特征校验属于本套件的 libXtst.so.6,
# 绝不触碰系统库或其他文件。
# =========================================================================
set -euo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
# 优先用 release/ 镜像产物, 其次 build/ 本地构建产物
if   [ -f "$SCRIPT_DIR/../release/libXtst.so.6" ]; then DEF_LIB="$SCRIPT_DIR/../release/libXtst.so.6";
elif [ -f "$SCRIPT_DIR/../build/libXtst.so.6" ];   then DEF_LIB="$SCRIPT_DIR/../build/libXtst.so.6";
else DEF_LIB="$SCRIPT_DIR/../release/libXtst.so.6"; fi
MARKER="windterm-patch-kit"

usage() { grep '^#' "$0" | tail -n +2; exit "${1:-0}"; }

CMD="${1:-}"; [ $# -gt 0 ] && shift || true
HOME_DIR=""; LIB_SRC=""
while [ $# -gt 0 ]; do
    case "$1" in
        --home)    HOME_DIR="$2"; shift 2 ;;
        --lib)     LIB_SRC="$2"; shift 2 ;;
        -h|--help) usage 0 ;;
        *) echo "未知参数: $1" >&2; usage 2 ;;
    esac
done

is_ours() {  # $1 = 文件; 判定是否本套件产物
    [ -f "$1" ] && grep -q "$MARKER" "$1" 2>/dev/null
}

case "$CMD" in
    install)
        [ -n "$HOME_DIR" ] || { echo "缺 --home" >&2; exit 2; }
        for n in WindTerm global terminal; do
            [ -e "$HOME_DIR/$n" ] || { echo "错误: $HOME_DIR 不是 WindTerm 根目录(缺 $n)" >&2; exit 1; }
        done
        SRC="${LIB_SRC:-$DEF_LIB}"
        [ -f "$SRC" ] || { echo "错误: 找不到产物 $SRC (先 cmake --build)" >&2; exit 1; }
        DST="$HOME_DIR/lib/libXtst.so.6"
        if [ -e "$DST" ] && ! is_ours "$DST"; then
            echo "错误: $DST 已存在且不属于本套件, 拒绝覆盖" >&2; exit 1
        fi
        cp -f "$SRC" "$DST"
        echo "已部署合并补丁影子库 → $DST"
        echo "生效方式: 直接启动 WindTerm(补丁在目录 lib/ 被自动加载)"
        echo "卸载: patchctl.sh uninstall --home $HOME_DIR"
        ;;
    uninstall)
        [ -n "$HOME_DIR" ] || { echo "缺 --home" >&2; exit 2; }
        DST="$HOME_DIR/lib/libXtst.so.6"
        if [ ! -e "$DST" ]; then
            echo "未部署, 无需卸载"; exit 0
        fi
        if ! is_ours "$DST"; then
            echo "错误: $DST 不属于本套件(可能是系统库副本), 拒绝删除" >&2; exit 1
        fi
        rm -f "$DST"
        echo "已卸载: $DST 已移除, WindTerm 恢复原样"
        ;;
    status)
        [ -n "$HOME_DIR" ] || { echo "缺 --home" >&2; exit 2; }
        DST="$HOME_DIR/lib/libXtst.so.6"
        SYS=$(ldd "$HOME_DIR/WindTerm" 2>/dev/null | awk '/libXtst\.so\.6/{print $3}')
        echo "libXtst.so.6 解析路径: ${SYS:-未解析}"
        if [ -e "$DST" ]; then
            if is_ours "$DST"; then
                V=$(grep -aoE "variant=[a-z]+" "$DST" | head -1)
                echo "已部署: $DST (本套件 ${V:-?} shadow)"
            else
                echo "已存在: $DST (非本套件产物)"
            fi
        else
            echo "未部署本套件影子库"
        fi
        ;;
    ""|-h|--help|help) usage ;;
    *) echo "未知命令: $CMD" >&2; usage 2 ;;
esac
