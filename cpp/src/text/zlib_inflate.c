/* 把 FreeType 自带的 zlib 解压部分合成一个编译单元：
   inflate.c 里的 inflate_fast / inflate_table 被声明为 static（FT 的私有改动），
   分开编译会缺定义，所以这里按 FT 自己的方式把它们包含进来。

   FT 的 zconf 把 memcpy 一族映射成 ft_memcpy 等符号（正常由 FreeType 目标提供），
   我们只用解压，这里直接用标准库实现补上。 */
#include <stddef.h>
#include <string.h>

void* ft_memcpy(void* dst, const void* src, size_t n) { return memcpy(dst, src, n); }
void* ft_memset(void* dst, int c, size_t n) { return memset(dst, c, n); }
int ft_memcmp(const void* a, const void* b, size_t n) { return memcmp(a, b, n); }

#include "inflate.c"
#include "inffast.c"
#include "inftrees.c"
