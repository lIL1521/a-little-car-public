package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

/**
 * 通用章节分割线 — 消除全项目中 18+ 处 [HorizontalDivider] 重复。
 *
 * 厚度 0.5dp，颜色 `outlineVariant`，与当前主题一致。
 */
@Composable
fun SectionDivider(modifier: Modifier = Modifier) {
    HorizontalDivider(
        thickness = 0.5.dp,
        color = MaterialTheme.colorScheme.outlineVariant,
        modifier = modifier
    )
}
