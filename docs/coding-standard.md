# 辰至半导体嵌入式软件编程规范 (V0.3)

## 文档元数据

| 属性 | 值 |
| :--- | :--- |
| **制定部门** | 软件研发部（北京辰至半导体有限公司） |
| **当前版本** | V0.3 |
| **发布/修订日期** | 2023-11-01（V0.3 修订：2024-06-03） |
| **适用范围** | 公司内部嵌入式软件（C语言为主）开发与代码审查 |
| **参考标准** | MISRA C:2012 (注：最新参考 MISRA C:2023)、SEI CERT C |

### 版本历史

| 版本号 | 修订内容 | 日期 | 作者 |
| :--- | :--- | :--- | :--- |
| V0.1 | 初始版本，参考 MISRA C:2012 等编码规范 | 2023/10/15 | 安然 |
| V0.2 | 更新规则，删除代码版本管理内容，更新排版 | 2023/11/02 | 安然，李飞 |
| V0.3 | 增加安全编码规则 | 2024/06/03 | 安然 |

---

## 0. 核心原则与规则等级说明

### 0.1 核心原则
1. **可读性与可维护性优先**：程序结构保持清晰、简单易懂，仅在必要的性能优化时才考虑牺牲部分可读性。
2. **安全与容错**：保证程序正确性、容错性，严格遵循 MISRA C 准则并配合静态代码检查工具。
3. **测试驱动**：提交代码必须通过单元测试。

### 0.2 规则等级定义（Agent 解析标识）

| 文档标记 | 统一标签 | 约束力说明 |
| :--- | :--- | :--- |
| **必须** | `[MUST]` | 强制遵守。若有违背，必须提交正式的偏差声明。 |
| **建议** | `[SHOULD]` | 应在合理可行范围内遵循。若违背，需在代码评审/检查中记录并说明原因。 |
| **可选** | `[MAY]` | 可作为编码参考，不做强制要求。 |
| **MISRA 强制** | `[MISRA-Mandatory]` | MISRA C 最高级别，绝不允许违背。 |
| **MISRA 必要** | `[MISRA-Required]` | MISRA C 必须遵守，违背需正式偏差审批。 |
| **MISRA 建议** | `[MISRA-Advisory]` | MISRA C 建议遵守。 |

---

## 1. 命名规范 (Naming)

### 1.1 通用与风格规则
* **[Rule 2.1] `[SHOULD]` 清晰明了**：标识符使用完整单词或公认缩写（如 `tmp`, `flg`, `stat`, `inc`, `dec`, `msg`, `resv`, `rec`）。
* **[Rule 2.2] `[SHOULD]` 避免无意义数字或怪异字符**。
  ```c
  /* BAD */
  #define GPT_0_TEST_
  void setSls00(UINT8 sls);

  /* GOOD */
  #define GPT_EXAMPLE_UNIT_TEST_
  void gptSetUdtMsgSls(UINT8 ucSls);
  ```
* **[Rule 2.3] `[MUST]` 特殊缩写注释**：若使用特殊约定或缩写，必须在源文件开头处注释说明。
* **[Rule 2.4] `[SHOULD]` 风格一致**：在符合项目规范前提下，个人命名风格需自始至终保持一致。
* **[Rule 2.14] `[SHOULD]` 互斥命名使用反义词组**：禁止将相反意义单词合并到一个名称中。
  * **常用反义词组**：`add/remove`, `begin/end`, `create/destroy`, `insert/delete`, `first/last`, `get/release`, `increment/decrement`, `up/down`, `put/get`, `add/delete`, `lock/unlock`, `open/close`, `min/max`, `old/new`, `start/stop`, `next/previous`, `source/target`, `show/hide`, `send/receive`, `source/destination`, `cut/paste`。
  * **反例**：`int addOrDelUser(UINT8 *userName);` -> **正例**：拆分为 `addUser` 和 `deleteUser`。

### 1.2 常量、结构体、枚举与变量命名
* **[Rule 2.5] `[MUST]` 常量/宏定义**：全部大写，下划线分隔；**第一个单词必须为模块头**；常数必须加括号并显式带类型后缀（如 `U`）。
  ```c
  #define GPT_STATUS_CALLBACK      (1U)
  #define GPT_RET_ERR_CODE_NULL    (2U)
  ```
* **[Rule 2.6] `[MUST]` 结构体命名**：全大写，下划线分隔，**首个单词为模块名，结尾必须为 `_T`**。
  ```c
  typedef struct PST_MSG_HDR_t
  {
      UINT32 version:4;
      UINT32 resvd:16;
      UINT32 msgLen;
  } PST_MSG_HDR_T;
  ```
* **[Rule 2.7] `[MUST]` 枚举命名**：全大写，下划线分隔，**首个单词为模块名，结尾必须为 `_E`**。
  ```c
  typedef enum
  {
      GPT_INST_ERROR = -2,
      GPT_INST_DEINIT = -1,
      GPT_INST_DEACTIVE = 0,
      GPT_INST_INIT
  } GPT_INST_STATE_E;
  ```
* **[Rule 2.8] `[MUST]` 禁止单字符变量名**：除局部循环变量 `i, j, k` 外，禁止使用单字符命名变量。
* **[Rule 2.9] `[MUST]` 变量大小写（小驼峰）**：首字母及首单词小写，后续单词首字母大写，**禁止使用下划线 `_` 分隔**。
  ```c
  UINT32 dccResetAddr;
  STATUS gptInstStatus;
  ```
* **[Rule 2.10] `[MUST]` 全局变量前缀**：头部必须有 `g_` + 模块名（静态全局为 `gs_` + 模块名），防止重名；同模块全局变量尽量集中于同一文件。
  ```c
  UINT8 g_fmaVariableName;
  char  gs_gptModuleName[GPT_MAX_STRING_LEN];
  ```
* **[Rule 2.11] `[MUST]` 模块全局变量结构体化**：模块的全局变量必须组织在同一个结构体中管理。
  ```c
  typedef struct
  {
      STP_BRIDGE_TABLE_T g_stpBridgeCfg;
      STP_PORT_CONFIG_T  g_stpPortCfg[HII_MAX_PORT_NUM];
  } STP_INFO_T;
  STP_INFO_T *g_stpGvar[HII_MAX_INSTANCE_NUM];
  ```
* **[Rule 2.12] `[MAY]` 变量类型前缀（可组合使用）**：

| 类型 | 描述 | 前缀 | 示例 |
| :--- | :--- | :--- | :--- |
| `*` | 指针 | `p` | `UINT8 *pucIndex;` |
| `[]` | 定长数组 | `a` (optional) | `UINT8 aMyVar[MAX_LEN];` |
| `char[]` | 字符串 | `s` | `char sTtiTx[64];` |
| `UINT8` | 8-bit 无符号整数 | `uc` (optional) | `UINT8 ucIndex;` |
| `UINT16` | 16-bit 无符号整数 | `us` (optional) | `UINT16 usPort;` |
| `UINT32` | 32-bit 无符号整数 | `ul` (optional) | `UINT32 ulErrorCode;` |
| `char` | 可显示字符 | `c` (optional) | `char cHexHigher4Bits;` |
| `int` / `UINT` | 依赖 OS 的不定长整数（不建议使用） | - | `int nIndex;` |
| `enum` | 枚举 | `e` (optional) | - |
| 复合组合 | 布尔全局 / 32位指针全局 | `gb_` / `pul_` | `BOOL gb_pslEnabled; UINT32 *pul_pslHandle;` |

* **[Rule 2.13] `[MUST]` 强制使用通用定长类型**：禁止直接使用基本数字类型（`char`, `short`, `int`, `long`, `long long`, `float`, `double`, `long double`），必须使用 `typedef` 定义的特定长度类型（如 `UINT8`, `UINT16`, `UINT32`）和通用错误码 `SG_ERROR_CODE_T`。

### 1.3 模块、目录与文件命名
* **[Rule 2.15] `[MUST]` 模块名与目录结构**：
  * 模块名不超过 **10 个字符**，首字符不得为数字。
  * 头文件名不得包含 `'`, `"`, `\`, `/*`, `//`。
  * 模块下至少包含小写的 `inc` 和 `src` 子目录（可选 `doc`）。
  ```text
  CODE_ROOT
  ├── include
  ├── infra
  │   └── module1
  └── func
      ├── module2
      │   ├── inc   (exported functions and definitions)
      │   ├── src   (source code)
      │   └── doc   (documents, test plans)
      └── module3
  ```
* **[Rule 2.16] `[MUST]` 模块属主**：每个模块必须有唯一属主（Owner），代码提交需属主审查通过。
* **[Rule 2.17] `[MUST]` 文件扩展名规范**：C: `*.c` | H: `*.h` | C++: `*.cpp` | Java: `*.java` | Assembler: `*.s` or `*.S` | HTML: `*.html`。

---

## 2. 排版与格式规范 (Formatting)

* **[Rule 3.1] `[MUST]` 缩进**：使用 **4 个空格**缩进，**严禁使用 TAB 键**。
* **[Rule 3.2] `[MUST]` 空行**：相对独立的程序块之间、变量说明之后必须加空行。
* **[Rule 3.3] `[MUST]` 长语句折行**：语句长度 > 80 字符时必须分行。普通长表达式在**低优先级操作符处**划分新行，**操作符放于新行之首**并适当缩进。
* **[Rule 3.4] `[MUST]` 条件/循环长表达式折行**：在低优先级操作符处划分新行，**操作符放于行尾**。
  ```c
  if ((taskno < g_sysMaxActTaskNumber) &&
      (sysN7statStatItemValid(statItem)))
  {
      /* program code */
  }
  ```
* **[Rule 3.5] `[MUST]` 长函数参数折行**：参数过长时适当分行并左对齐。
* **[Rule 3.6] `[MUST]` 单行单语句**：严禁将多条短语句写在同一行。
* **[Rule 3.7] `[MUST]` 控制语句强制加括号**：`if`, `for`, `do`, `while`, `case`, `switch`, `default` 自占一行；无论执行体有几行，**必须加 `{}`**。
* **[Rule 3.8] `[SHOULD]` 常量放比较表达式左侧**：如 `if (NULL == pUserCR)`，防止误将 `==` 写成 `=`。
* **[Rule 3.9] `[SHOULD]` 大括号风格（Allman 风格）**：`{` 和 `}` 各独占一行、同一列对齐，并与引用它们的语句左对齐。
* **[Rule 3.10] `[MUST]` 空格规范**：
  * **加空格**：逗号/分号**后**；双目操作符（`=`, `+=`, `+`, `%`, `&&`, `&`, `<<`, `^`, `>=` 等）**前后**；关键字（`if`, `for`, `while`, `switch`）与左括号 `(` 之间。
  * **不加空格**：单目操作符（`!`, `~`, `++`, `--`, `&`, `*`）与操作数之间；成员操作符（`->`, `.`）前后；已足够清晰时的括号内侧。
  * 禁止连续留两个以上空格。

---

## 3. 注释与头文件规范 (Comments & Headers)

### 3.1 注释原则与格式
* **[Rule 4.1] `[MUST]` 注释率**：源程序有效注释量必须在 **20% 以上**（建议 20%~30%）。
* **[Rule 4.2] `[SHOULD]` 注释语法**：C 代码禁止使用 `//`，**必须使用 `/* ... */`**。
* **[Rule 4.3] `[MUST]` 禁止注释掉代码段**：禁用废弃/不编译的代码段时，**必须使用条件编译**（`#if 0` 或 `#ifdef`），禁止用注释符包裹。
* **[Rule 4.7] `[MUST]` 同步维护与统一格式**：边写边注，修改代码同步修改注释，及时删除无用注释。
* **[Rule 4.8 / 4.9] `[SHOULD]` 准确且少用缩写**：内容清楚无二义性，避免非常用缩写。
* **[Rule 4.10 / 4.15 / 4.16] `[MUST]` 位置与缩进**：注释只能放在代码的**上方或右方**，**严禁放在下方**；与所描述代码保持同样缩进；放在上方时，**必须与其上面的代码用空行隔开**。
* **[Rule 4.11] `[MUST]` 物理含义注释**：非充分自注释的变量、常量、宏在声明时必须注释物理含义（上方或右方）。
* **[Rule 4.12] `[MUST]` 数据结构注释**：数组、结构体、枚举的总体说明放上方，**每个域的说明放右方**。
* **[Rule 4.13] `[MUST]` 全局变量注释**：必须详述功能、取值范围、读写函数及存取注意事项。
* **[Rule 4.14] `[MUST]` 特殊处理注释**：特殊处理或方案变更必须注释原因。
* **[Rule 4.17] `[SHOULD]` 关键语句注释**：变量定义及分支/循环语句应编写注释。
* **[Rule 4.18] `[MUST]` 禁止行中插注**：除 PC-LINT 等工具标记外，避免在表达式中间插入注释。
* **[Rule 4.19 / 4.20] `[SHOULD]` 自注释与意图注释**：优先通过命名实现自注释；注释应解释功能与意图（Why），而非复述代码动作（What）。
* **[Rule 4.21] `[MAY]` 块结束标记**：长嵌套块结束右方加标记，如 `} /* end of if (flag) */`。
* **[Rule 4.22] `[SHOULD]` 全英文注释**：嵌入式软件的注释必须全部使用英文。

### 3.2 头文件与文件头/函数头模板
* **[Rule 4.4-1] `[MUST]` Git 提交**：commit 时必须填写充分、准确的 message。
* **[Rule 4.4-2] `[MUST]` 头文件防重包含**：必须使用 `#ifndef / #define / #endif`。
* **[Rule 4.4-3 / 4.4-4] `[MUST]` Include 规范**：标准库用 `#include <filename.h>`，非标准库用 `#include "filename.h"`。
* **[Rule 4.4-5] `[MUST]` 头文件内容**：头文件**只存放“声明”**，不存放“定义”。
* **[Rule 4.4-6] `[SHOULD]` 声明与定义分离**：无论函数体多小，都将定义与声明分开。
* **[Rule 4.4 / 4.5] `[MUST]` 文件头注释模板**（包含版权、模块名、文件名、作者、描述、修改日志）：
  ```c
  /**********************************************************************
   * Copyright 2023-2024 Star-Gather
   * All rights reserved.
   * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Star-Gather, INC.
   * The copyright notice above does not evidence any actual or intended
   * publication of such source code.
   *
   * Subsystem:   XXX
   * File:        XXX.h / XXX.c
   * Description: Template for C header/source files.
   **********************************************************************/
  #ifndef FILENAME_H
  #define FILENAME_H
  /* ... */
  #endif /* FILENAME_H */
  ```
* **[Rule 4.6 / 4.6-1 / 4.6-2] `[MUST]` / `[SHOULD]` 函数头注释模板**：外部函数**必须**有函数头注释，内部函数强烈建议有。
  ```c
  /****************************************************************************
   * Function Name:    XXX_ExternFunc
   * Input:            param1 - meaning;
   *                   param2 - meaning;
   * Output:           If no output parameters, can be "void" or omitted.
   * Returns:          Return value descriptions
   * Description:      Performs xxx functions.
   * Note:             Any special note. (Optional)
   ***************************************************************************/
  STATUS XXX_ExternFunc(UINT8 param1, UINT32 param2);
  ```

---

## 4. 变量、指针与数据结构 (Variables & Structures)

* **[Rule 5.1] `[MUST]` 严禁全局变量作模块接口**：减少公共变量，绝对禁止用全局变量作为模块间接口（必须通过函数封装并考虑信号量互斥）。
* **[Rule 5.2 / 5.3] `[SHOULD]` 公共变量规范**：明确含义/作用/取值范围及关系；赋值前做合法性检查防越界。
* **[Rule 5.4] `[MUST]` 禁止同名遮蔽**：防止局部变量与公共变量同名。
* **[Rule 5.5] `[MUST]` 禁止未初始化右值 & 释放后置空**：严禁使用未初始化的变量作右值；`free()` 后必须显式将指针赋值为 `NULL`。
* **[Rule 5.5-1 / 5.5-2] `[MUST]` 指针初始化**：指针变量定义时必须赋初值 `NULL`；定长指针数组定义时赋 `NULL`，变长/多级指针在 `malloc` 时赋 `NULL`。
* **[Rule 5.14] `[MUST]` 声明强制赋初值**（MISRA C Rule 9.1）：指针变量、资源描述符变量、`bool` 变量声明必须赋初值（全局/静态变量编译期自动置 0/NULL，可豁免）。
* **[Rule 5.15] `[MUST]` 严禁对指针做 `sizeof`**（MISRA C Rule 9.1）：防止如 `memset(gptBuffer, 0, sizeof(gptBuffer))` 的错误。
* **[Rule 5.7 / 6-7-1] `[MUST]` 数组下标约定**：各模块内部数组下标**必须从 0 开始**；模块间具有下标含义的参数传递**统一从 1 开始**。
* **[Rule 5.8 / 5.9] `[SHOULD]` 结构体设计**：元素个数适中（过多则拆分子结构）；考虑前向兼容与版本升级预留空间。
* **[Rule 5.10] `[SHOULD]` 避免不必要类型转换**。
* **[Rule 5.11] `[MUST]` 自定义类型自描述**：优先复用通用 `typedef` 类型。
* **[Rule 5.12] `[MUST]` 跨 CPU 字节序与对齐**：分布式/跨平台通信数据结构必须考虑字节序、位域顺序及字节对齐。
* **[Rule 5.13] `[MUST]` 结构体成员内存紧凑对齐**：合理排列成员避免内存“空洞”（32位系统：`UINT16` 按 2 字节对齐，`UINT32` 按 4 字节对齐）。
  ```c
  /* GOOD: 8 bytes total, no padding hole */
  typedef struct
  {
      UINT8  ucIndex;
      UINT8  ucCharValue;
      UINT16 usShortValue;
      UINT32 ulLongValue;
  } SAMPLE_MESSAGE_T;

  /* BAD: 12 bytes total, 2 holes */
  typedef struct
  {
      UINT8  ucIndex;
      UINT16 usShortValue;
      UINT8  ucCharValue;
      UINT32 ulLongValue;
  } SAMPLE_MESSAGE_BAD_T;
  ```

---

## 5. 宏定义规范 (Macros)

* **[Rule 6.1] `[MUST]` 完备括号**：宏定义表达式整体及每个参数都必须加括号。
  ```c
  /* BAD */
  #define RECTANGLE_AREA(a, b) (a) * (b)
  /* GOOD */
  #define RECTANGLE_AREA(a, b) ((a) * (b))
  ```
* **[Rule 6.2] `[MUST]` 多条表达式使用 `do { ... } while(0)` 包裹**。
  ```c
  #define INIT_RECT_VALUE(a, b) \
  do { \
      (a) = 0; \
      (b) = 0; \
  } while (0)
  ```
* **[Rule 6.3] `[MUST]` 禁止宏参数产生副作用**：调用宏时不允许参数发生变化（如严禁 `SQUARE(a++)`）。
* **[Rule 6.4] `[MUST]` 宏内部暂态变量防重名**：不得与宏输入参数重名。
* **[Rule 6.5] `[MUST]` 禁止保留标识符命名**（MISRA C Rule 1.3, 21.2）：宏名不得以 `__` 开头，或以 `_` 开头后跟大写字母。

---

## 6. 函数、过程与安全编码 (Functions & Safety)

### 6.1 运行时安全与动态检查
* **[Rule 7.1] `[MUST]` 关键位置添加动态检查**：
  * **算术检查**：防范上溢、下溢、除零、移位丢失有效位，注意运算顺序。
  * **指针与数组**：指针运算不得越出所属数组边界；数组索引使用前必须检查范围。
  * **函数参数与指针引用**：传给库函数前检查有效性；引用指针前检查非 `NULL`。
  * **动态存储**：若使用动态分配，必须检查是否成功并有降级/恢复策略（注：MISRA Dir 4.12 要求不得使用动态内存分配）。
* **[Rule 7.2 / 7.3] `[SHOULD]` / `[MUST]` 汇编隔离**：所有汇编使用须记录在案；必须封装在汇编函数、C 函数（C99 首选内联函数）或宏中。
* **[Rule 7.4-a] `[MUST]` 返回值/错误码处理**：对所调用函数的返回值和错误返回码必须仔细、全面处理。
* **[Rule 7.4-b] `[MUST]` 循环退出条件**：循环必须有明确退出条件（OS 主流程无限循环除外）。
* **[Rule 7.4-c] `[MUST]` 整数运算安全**：严防溢出、反转、除零。
* **[Rule 7.4-d] `[MUST]` 禁止有符号整数位运算**。
* **[Rule 7.4-e] `[MUST]` 禁止整数与指针互相转换**。
* **[Rule 7.4-f] `[MUST]` 禁止对指针进行逻辑或位运算**（`&&`, `||`, `!`, `~`, `>>`, `<<`, `&`, `|`, `^`）。

### 6.2 可重入性与参数设计
* **[Rule 7.5] `[MUST]` 可重入函数局部变量**：使用 `auto` 局部变量或寄存器变量，避免 `static` 局部变量。
* **[Rule 7.6] `[MUST]` 可重入函数全局变量保护**：若使用全局变量，必须通过关中断、信号量等手段保护。
* **[Rule 7.7] `[MUST]` 参数合法性检查归属**：项目组需明确由调用者还是被调用者检查，**缺省由被调用者负责**。
* **[Rule 7.8] `[MUST]` 输入指针必须加 `const`**：防止输入内容被意外修改。
* **[Rule 7.9] `[SHOULD]` 输出指针避免作工作变量**：先用局部变量计算，最后一次性赋值给输出指针。
* **[Rule 7.11] `[SHOULD]` 慎用 `BOOL` 参数**：含义自明时才使用。
* **[Rule 7.15] `[SHOULD]` 避免多参数函数**：去掉无用参数，紧密相关参数封装为结构体指针传递。
* **[Rule 7.16] `[SHOULD]` 非调度函数避免控制参数**：拆分函数以降低控制耦合，尽量只使用数据参数。
* **[Rule 7.17] `[SHOULD]` 检查非参数输入**：对全局变量、数据文件等非参数输入进行有效性检查。

### 6.3 函数规模、内聚与接口规范
* **[Rule 7.10] `[SHOULD]` 函数规模**：尽量限制在 **200 行以内**（不含注释与空行）。
* **[Rule 7.12] `[SHOULD]` 长成员引用**：频繁引用长结构成员时可用语义相当的宏代替。
* **[Rule 7.13 / 7.14] `[SHOULD]` 单一职责**：为清晰简单功能编写函数，不要设计多用途面面俱到的函数。
* **[Rule 7.18] `[MUST]` 函数命名**：准确描述功能；使用动宾词组（如 `gptPrintRecord`）；避免 `process`、`handle` 等模糊动词；**避免在函数名中使用下划线**。
* **[Rule 7.19 / 7.20 / 7.21] `[SHOULD]` 返回值与类型转换**：返回值清晰明了，尽量使用通用错误类型；避免返回值或传参时的隐式/强制类型转换。
* **[Rule 7.22 / 7.23 / 7.24 / 7.25] 消除坏味道**：避免垃圾代码；禁止随机内聚（无关语句放同一函数）；消除重复代码块；功能不明确且仅被单一上级调用的过小函数应考虑合并。
* **[Rule 7.26] `[SHOULD]` 合理扇入扇出**：设计高扇入、合理扇出（常规 3~5，**< 7**）的函数。
* **[Rule 7.27] `[SHOULD]` 减少递归**：避免函数自身或间接递归调用。
* **[Rule 7.28-ext] `[MUST]` 禁止对外头文件定义 `static inline` 函数**：避免未调用该函数的包含模块产生编译告警。
* **[Rule 7.29-ext] `[MUST]` 禁止 `extern` 声明函数**：禁止在头文件中函数声明加 `extern`；调用外部函数必须通过包含头文件实现。

---

## 7. 可读性规范 (Readability)

* **[Rule 8.1] `[MUST]` 括号明确优先级**：严禁依赖默认运算符优先级。
  ```c
  /* BAD: parsed as a | (b < c) & d */
  if (a | b < c & d)
  /* GOOD */
  if ((a | b) < (c & d))
  ```
* **[Rule 8.2] `[MUST]` 禁止魔法数字**：涉及物理状态或物理意义的常量，必须使用有意义的枚举或宏代替。

---

## 8. 可测性与日志调试 (Testability & Logging)

* **[Rule 9.1] `[MUST]` 统一调试打印格式**：至少包含**模块名（或源文件名）和行号**。
* **[Rule 9.2 / 9.3 / 9.4] `[SHOULD]` 测试支持**：为单元测试预留测试点（通过调测开关装卸）；构造覆盖边界值/极端情况的测试用例；提供完善调试命令。
* **[Rule 9.5] `[MUST]` 调试打印分级控制**：打印开关必须分级控制，建议支持多 `instance` 独立控制。
* **[Rule 9.6] `[MUST]` 禁止直接调用 `printf`**：每个模块必须封装独立的打印函数，**打印开关默认全关**，单条打印长度控制在 **75 字节以内**。
* **[Rule 9.7] `[MUST]` 防错处理**：处理错误状态后，再使用断言或 LOG 记录错误。
* **[Rule 9.8] `[MUST]` 断言必须宏封装**：禁止直接调用系统提供的 `assert()`。
* **[Rule 9.9] `[MUST]` 区分错误检查与断言**：**运行时可能发生的错误，严禁使用断言**。
* **[Rule 9.10 / 9.11] `[SHOULD]` 串口频率与时序影响**：控制打印频率，避免串口垃圾输出及打印耗时掩盖时序问题。

---

## 9. MISRA C:2012 核心规则速查表

> 若本规范与 MISRA C 指南有出入，以 MISRA C 为准。静态检查工具配置将根据最终遵循版本（2012/2023）执行。

| 分类 | 规则编号 | 等级 | 核心要求摘要 |
| :--- | :--- | :--- | :--- |
| **实施/构建/追溯** | Dir 1.1 / 2.1 / 3.1 / 4.1 | Required | 记录实现定义行为；零编译错误；代码可追溯至书面要求 |
| **代码设计** | Dir 4.3 / 4.7 / 4.10 / 4.11 / 4.12 | Required | 汇编隔离；检查函数返回值；防头文件重包含；检查库函数参数；**禁用动态内存分配** |
| | Dir 4.2 / 4.4 / 4.5 / 4.6 / 4.8 / 4.9 / 4.13 | Advisory | 记录汇编；不注释代码；标识符无混淆；定长 typedef；优先函数而非宏；按序调用资源 |
| **标准 C 环境** | Rule 1.1 / 1.3 | Required | 遵循标准 C 语法；**不得发生未定义或严重未指定行为** |
| | Rule 1.2 | Advisory | 不使用语言扩展 |
| **未使用代码** | Rule 2.1 / 2.2 | Required | **禁止不可达代码 (unreachable) 与无效代码 (dead code)** |
| | Rule 2.3 ~ 2.7 | Advisory | 不保留未使用的类型、标签、宏、执行标签、变量 |
| **注释与词汇** | Rule 3.1 / 3.2 | Required | 注释内不含 `/*`、`//`；`//` 注释不用 `\` 换行 |
| | Rule 4.1 / 4.2 | Required/Adv | 八/十六进制转义序列明确终止；禁用三字母词 |
| **标识符** | Rule 5.1 ~ 5.8 | Required | 外部/同作用域/宏/typedef/tag/全局标识符唯一且不遮蔽 |
| **类型与常量** | Rule 6.1 / 6.2 | Required | 位域类型合法；单比特位域不可声明为有符号 |
| | Rule 7.1 ~ 7.4 | Required | 禁八进制；无符号加 `u/U`；禁用小写 `l` 后缀；字符串常量仅赋给 `const char*` |
| **声明与定义** | Rule 8.1 ~ 8.6 / 8.8 / 8.10 / 8.12 / 8.14 | Required | 类型显式；函数原型带命名形参；声明一致；全局单处定义；内部加 `static`；内联加 `static`；枚举隐式值唯一；禁用 `restrict` |
| | Rule 8.7 / 8.9 / 8.11 / 8.13 | Advisory | 局部化作用域；外部数组指明大小；指针尽量指向 `const` |
| **初始化** | Rule 9.1 | **Mandatory** | 自动存储变量读取前必须初始化 |
| | Rule 9.2 ~ 9.5 | Required | 聚合体用 `{}`；禁止数组部分或重复初始化；指定初始化须指明数组大小 |
| **类型模型** | Rule 10.1 ~ 10.4 / 10.6 ~ 10.8 | Required | 操作数基本类型匹配；禁止向更窄/不同类型隐式赋值；复合表达式禁止不当宽化/强转 |
| **指针转换** | Rule 11.1 ~ 11.3 / 11.6 ~ 11.9 | Required | 禁函数指针强转；禁不同对象指针强转；禁 `void*` 与算术转换；禁去 `const/volatile`；空指针仅用 `NULL` |
| | Rule 11.4 / 11.5 | Advisory | 避免指针与整数转换、`void*` 转对象指针 |
| **表达式与副作用** | Rule 12.2 / 13.1 / 13.2 / 13.5 | Required | 移位右操作数合法；初始化列表与 `&&/||` 右操作数无持久副作用 |
| | Rule 13.6 | **Mandatory** | `sizeof` 操作数不得包含可能产生副作用的表达式 |
| | Rule 12.1 / 12.3 / 12.4 / 13.3 / 13.4 | Advisory | 优先级明确；禁逗号运算符；常量表达式防无符号回绕；`++/--` 与赋值不混用副作用 |
| **控制流** | Rule 14.1 ~ 14.4 / 15.2 / 15.3 / 15.6 / 15.7 | Required | 循环计数器非浮点；控制表达式为布尔型且非常量；循环/分支加 `{}`；`if..else if` 必须以 `else` 结尾 |
| | Rule 15.1 / 15.4 / 15.5 | Advisory | 禁用 `goto`；循环最多一个 `break/goto`；函数单一出口 |
| **Switch 语句** | Rule 16.1 ~ 16.7 | Required | 格式正确；标签在最外层；每子句无条件 `break`；必有 `default`（首或尾）；至少两子句；非布尔表达式 |
| **函数** | Rule 17.1 / 17.2 / 17.7 | Required | 禁 `<stdarg.h>`；**禁递归**；非 `void` 返回值必须使用 |
| | Rule 17.3 / 17.4 / 17.6 | **Mandatory** | 禁隐式声明；非 `void` 函数全路径显式 `return`；数组形参 `[]` 内禁 `static` |
| **指针与数组** | Rule 18.1 ~ 18.3 / 18.6 ~ 18.8 | Required | 指针算术/减法/比较限于同一数组；禁返回局部变量地址；禁灵活数组与变长数组 (VLA) |
| | Rule 18.4 / 18.5 | Advisory | 避免指针 `+/-` 运算；最多两层指针嵌套 |
| **重叠存储** | Rule 19.1 | **Mandatory** | 禁止将对象赋值或复制到重叠对象 |
| | Rule 19.2 | Required | **禁止使用 `union` 关键字** |
| **预处理指令** | Rule 20.2 ~ 20.4 / 20.6 ~ 20.9 / 20.11 ~ 20.14 | Required | 合法 `#include`；宏不与关键字重名；宏参数加括号；`#if` 结果为 0/1 且标识符已定义；预处理成对同文件 |
| **标准库** | Rule 21.1 ~ 21.11 | Required | 禁重定义保留标识符；禁 `<stdlib.h>` 动态内存/`atof/atoi/atol/abort/exit/getenv/system/bsearch/qsort`、`<setjmp.h>`、`<signal.h>`、标准 I/O、时间日期、`<tgmath.h>` |
| **资源** | Rule 22.1 / 22.3 | Required | 动态资源显式释放；同一文件不同时以读写流打开 |
| | Rule 22.2 / 22.4 ~ 22.6 | **Mandatory** | 仅释放标准库分配内存；禁写只读流；禁解引用或关闭后使用 `FILE*` |

> **延伸参考**：SEI CERT C Coding Standard (`https://wiki.sei.cmu.edu/confluence/display/c/SEI+CERT+C+Coding+Standard`)

---

## 10. Agent 代码生成与审查快速自检清单 (Checklist)

Agent 在编写或审查 C 代码时，请逐项核对以下高危必检项：

- [ ] **类型**：是否全部使用 `UINT8/UINT16/UINT32` 等定长类型，而非 `int/short/long`？
- [ ] **命名**：变量小驼峰无下划线？宏/结构体(`_T`)/枚举(`_E`)全大写且带模块前缀？全局带 `g_` / `gs_`？
- [ ] **排版**：4 空格缩进无 TAB？大括号 Allman 风格独占一行？`if/for/while` 必带 `{}`？常量放 `==` 左侧？
- [ ] **注释**：全英文且只用 `/* */`（禁用 `//`）？外部函数有完整函数头注释？无注释掉的废弃代码？
- [ ] **头文件**：有 `#ifndef/#define/#endif`？只含声明不含定义？无 `extern` 函数声明、无 `static inline` 函数？
- [ ] **初始化与指针**：指针/布尔/资源变量声明即初始化？`free()` 后置 `NULL`？未对指针做 `sizeof`？输入指针加 `const`？
- [ ] **宏安全**：参数与整体完备括号？多语句使用 `do { ... } while(0)`？调用无 `a++` 等副作用？
- [ ] **控制流与安全**：`if...else if` 以 `else` 结尾？`switch` 有 `default` 且每项有 `break`？无递归、无 `union`、无动态内存？
- [ ] **日志与断言**：无直接 `printf()`？无直接 `assert()`？无运行时错误使用断言？
