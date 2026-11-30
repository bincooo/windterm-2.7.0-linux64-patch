/* replacements.c — 三组替换的精确字节(勿改动, 与 .term 逐字节匹配) */
#include "replacements.h"

/* 62 bytes: OSC 133 NotifyCommand 语法(左填充空格保证等长替换) */
const char WT_A_OLD[] = "                                   (?<type>[AB]|C;?|D(;\\\\d+)?)";
const char WT_A_NEW[] = "(?<type>[AB]|C;?|D(?:;\\\\d+)?)(?:;[^\\\\x07\\\\x1b\\\\x9c]*)?        ";

/* 89 bytes: IgnoreControlCharacter 增加通用 CSI 兜底 */
const char WT_B_OLD[] = "                                                 [\\\\x01-\\\\x04\\\\x06\\\\x10-\\\\x1a\\\\x1c-\\\\x1f]";
const char WT_B_NEW[] = "(?:(?&CSI)[0-?]*[\\\\x20-\\\\x2f]*[@-~]|[\\\\x01-\\\\x04\\\\x06\\\\x10-\\\\x1a\\\\x1c-\\\\x1f])            ";

/* 31 → 123 bytes: OSC 组内部插入通用 OSC 兜底(必须位于 CheckControlCharacter 之前) */
const char WT_C_OLD[] = "# ITERM2\r\n\t\t\t) ((?&ST)|(?&BEL))";
const char WT_C_NEW[] = "# ITERM2\r\n\t\t\t| (?<IgnoreControlCharacter> [\\\\d]+; [^\\\\x07\\\\x1b\\\\x9c]*) # Ignore unknown OSC sequence\r\n\t\t\t) ((?&ST)|(?&BEL))";

int wt_repl_needed(const void *ba, wt_indexof_fn indexof)
{
    if (!ba || !indexof)
        return 0;
    return indexof(ba, WT_A_OLD, 0) >= 0
        || indexof(ba, WT_B_OLD, 0) >= 0
        || indexof(ba, WT_C_OLD, 0) >= 0;
}

void wt_repl_apply(void *ba, wt_replace_fn replace)
{
    if (!ba || !replace)
        return;
    replace(ba, WT_A_OLD, (int)sizeof(WT_A_OLD) - 1, WT_A_NEW, (int)sizeof(WT_A_NEW) - 1);
    replace(ba, WT_B_OLD, (int)sizeof(WT_B_OLD) - 1, WT_B_NEW, (int)sizeof(WT_B_NEW) - 1);
    replace(ba, WT_C_OLD, (int)sizeof(WT_C_OLD) - 1, WT_C_NEW, (int)sizeof(WT_C_NEW) - 1);
}
