# 蓄热砖交班台

用于复核一块固体蓄热砖在波动电力下能向哪些热用户供热。输入是本地合成班表，输出按实际交付计量。模型只供离线计算，不能用于现场控制。

## 构建与运行

Linux 下使用 C++17、Clang 14.0.6 和 CMake 3.25.1，仅依赖标准库。构建目录须可执行。用独立目录运行带 AddressSanitizer 的检查。峰值常驻内存取普通进程的 Linux VmHWM，单位 KiB，不计编译器。

```sh
cmake -S . -B /tmp/normal -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/normal -j4
ctest --test-dir /tmp/normal -V
/tmp/normal/brickshift run cases/memory.plan --reference --rss
cmake -S . -B /tmp/safe -DSANITIZE=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/safe -j4
ctest --test-dir /tmp/safe -V
/tmp/safe/brickshift run cases/limit.plan --gaps --reference
```

要查交班前一段供热的去向，可以先在第六分钟保存，在同一班表上接班。终点是下一段的起点，已入账的分钟不再执行。

```sh
/tmp/normal/brickshift run cases/sun.plan --until 6 --trace --save /tmp/a.state
/tmp/normal/brickshift show cases/sun.plan /tmp/a.state
/tmp/normal/brickshift reserve cases/sun.plan /tmp/a.state
/tmp/normal/brickshift profile cases/sun.plan /tmp/a.state
/tmp/normal/brickshift run cases/sun.plan --from /tmp/a.state --save /tmp/b.state --gaps
/tmp/normal/brickshift compare cases/sun.plan /tmp/a.state /tmp/b.state
```

## 班表

空白分隔，井号后为注释。时间为从零开始的整数分钟，区间含起点、不含终点。温度用摄氏度，功率用 kW，热量用 kWh。

- 唯一的 `brick N C D k floor ceiling reset hold pump` 定义等长小区数、整砖热容、归一化扩散率、每小时散热系数、保护下限和上限、复归温度、最少闭锁分钟和总泵功率。N 为 8 至 512，C 为 0.1 至 10000 kWh/K，D 为每小时 0 至 0.5，k 为每小时 0 至 5。下限在 −50 至 450 之间，上限至少高 1 度且不超过 600 度。复归点在下限到上限以下 0.01 度之间，闭锁 1 至 1440 分钟。
- 唯一的 `initial base slope bow` 给出初温的常数项、一次和二次余弦振幅，各节点须在保护范围内。
- `period first until room power bias` 按时间连续铺满全班，最多七天。室温在保护范围内。输入电力及总泵功率均为 0 至 100000，偏向系数取 −1 至 1，正值偏左。
- `ticket id L|R first until rank kWh maxPower grade` 对应一张工单，标识由一至四十个英文字母、数字、短横线或下划线组成，大小写敏感，最多 256 张且不得重名。时间窗必须在班内，优先级为 0 至 99，需求为 0.000001 至 1 亿，单票功率在 0.00001 至 100000 之间，品位温度在保护范围内。

## 传热与计量口径

砖长归一为 1，两端绝热。令 c 为 cos(πx)。初温为 base + slope·c + bow·cos(2πx)。温度对小时的变化率由 D 倍的空间二阶导数、向室温的线性散热，以及净输入除以 C 组成。加热分布为实际功率乘以 (1 + bias·c)，左、右回路分别按 (1 + c)、(1 − c) 分布取热。盘管温度也用对应权重在全长积分。端点积分权重减半。库存以保护下限为零点。室温回暖可以产生负损耗。

空间用四阶中心差分，端部偶延拓。时间用四阶 Runge–Kutta，在一分钟内取等长稳定子步。保护和品位依据分钟起点及各个完整子步末的节点和盘管读数，未承诺捕获两次采样之间的极值。数值比较容差为 1e−9。对实际执行功率，`--reference` 从零时刻用独立连续余弦模态解核对各分钟末的场、边界、盘管和累计散热，不重新决定开关。边界检验与三套网格收敛结果见 physics 测试。

## 供热和保护

每分钟开始时，闭锁已满且最高温不高于复归点才允许再加热。若当分钟不取热就会越过上限，整分钟拒收电力并开始闭锁，依旧允许供热。最早复归分钟为脱扣分钟加 hold。即使当分钟复归也可能立即再次脱扣。

每分钟从总泵满档开始。开窗且未结清的工单先看起点品位，合格者按优先级数值、截止时刻、标识升序分配，受剩余需求与功率上限约束。试供期间任一节点低于保护下限，整轮作废，总泵降四分之一额定功率并重新排队，最低零档。若未越下限，但有工单的盘管最低温低于品位要求，这些工单在本档退出，本档其余工单从分钟起点重试。新档重新核准资格。仅最终执行量入账，剩余需求不跨过截止时间。被动状态也无法守住保护范围时中止，绝不裁剪温度。

## 交班复核

- `--trace` 输出本次执行的分钟和工单记录，功率不为零的分钟按实供计时。断供是窗口内尚欠热且整分钟未供，原因包括温度、泵容量和下限保护。`--gaps` 仅列本次执行段内的连续断供，汇总中最长断供跨交班连续计算，同长取最早一次。
- `show` 的 received 是累计交付，overdue 是已到期欠供，outstanding 是仍可交付的余量。first、last 是实际供热的首末分钟，filled_at、gap_end 是排他终点。未发生时显示 −1。loss 为向环境净散热，residual 为期初加实收、减交付、减损耗、减期末。
- `profile` 导出节点和各节点代表的库存。`reserve` 对尚未到期且未结清的各个品位，按节点间线性插值，列出严格高于该温度的连续区域和相对该品位的热量。等温点分隔两个区域。不同品位的余热不可相加，也不保证能通过盘管交付。
- `compare` 比较同一班表两个时刻的场和账单增量。检查点按规范化班表绑定，空白与注释不影响身份，改动工单顺序也会改变身份。使用单写者、本地文件系统。先校验临时档再同目录改名，写失败保留上一档。校验和用于发现误损，无法鉴别蓄意篡改。错误写到标准错误并返回 2。
