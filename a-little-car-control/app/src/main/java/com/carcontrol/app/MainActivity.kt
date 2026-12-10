package com.carcontrol.app

import android.content.Intent
import android.os.Bundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.material3.adaptive.navigationsuite.NavigationSuiteScaffold
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.tooling.preview.Preview
import com.carcontrol.app.data.repository.ColorOverridesRepository
import com.carcontrol.app.ui.screens.ControlScreen
import com.carcontrol.app.ui.screens.HomeScreen
import com.carcontrol.app.ui.screens.SettingsScreen
import com.carcontrol.app.ui.screens.UiColorAdjustmentScreen
import com.carcontrol.app.ui.theme.CarControlTheme
import com.carcontrol.app.ui.theme.ColorOverridesState
import dagger.hilt.android.AndroidEntryPoint
import javax.inject.Inject

@AndroidEntryPoint
class MainActivity : ComponentActivity() {
    private var backPressedTime = 0L

    @Inject lateinit var colorOverridesRepository: ColorOverridesRepository

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()

        // 返回键二次确认退出
        onBackPressedDispatcher.addCallback(
            this@MainActivity,
            object : OnBackPressedCallback(true) {
                override fun handleOnBackPressed() {
                    val currentTime = System.currentTimeMillis()
                    if (currentTime - backPressedTime > 2000) {
                        backPressedTime = currentTime
                        Toast.makeText(this@MainActivity, "再按一次退出应用", Toast.LENGTH_SHORT).show()
                    } else {
                        finishAffinity()
                    }
                }
            }
        )

        setContent {
            CarControlTheme {
                CarControlApp(
                    onRestartApp = {
                        // 重启 Activity（用于清除所有数据/重置OTP后）
                        val intent = packageManager.getLaunchIntentForPackage(packageName)
                        intent?.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
                        startActivity(intent)
                        finishAffinity()
                    },
                    loadColorOverrides = { state -> colorOverridesRepository.loadInto(state) },
                    saveColorOverrides = { state -> colorOverridesRepository.saveFrom(state) }
                )
            }
        }
    }
}

@Composable
fun CarControlApp(
    onRestartApp: () -> Unit = {},
    loadColorOverrides: (ColorOverridesState) -> Unit = {},
    saveColorOverrides: (ColorOverridesState) -> Unit = {}
) {
    var currentDestination by rememberSaveable { mutableStateOf(AppDestinations.HOME) }
    val colorOverrides = remember { ColorOverridesState() }
    var showColorAdjustment by rememberSaveable { mutableStateOf(false) }

    // 从 DataStore 加载颜色偏好
    LaunchedEffect(Unit) {
        loadColorOverrides(colorOverrides)
    }

    CarControlTheme(colorOverrides = colorOverrides) {
        AnimatedContent(
            targetState = showColorAdjustment,
            transitionSpec = {
                if (targetState) {
                    (slideInHorizontally { it } + fadeIn())
                        .togetherWith(slideOutHorizontally { -it } + fadeOut())
                } else {
                    (slideInHorizontally { -it } + fadeIn())
                        .togetherWith(slideOutHorizontally { it } + fadeOut())
                }
            },
            label = "colorAdjustmentTransition"
        ) { isShowing ->
            if (isShowing) {
                UiColorAdjustmentScreen(
                    colorOverrides = colorOverrides,
                    onBack = { showColorAdjustment = false },
                    onSave = { saveColorOverrides(colorOverrides) }
                )
            } else {
                NavigationSuiteScaffold(
                    navigationSuiteItems = {
                        AppDestinations.entries.forEach {
                            item(
                                icon = {
                                    Icon(
                                        painterResource(it.icon),
                                        contentDescription = it.label
                                    )
                                },
                                label = { Text(it.label) },
                                selected = it == currentDestination,
                                onClick = { currentDestination = it }
                            )
                        }
                    }
                ) {
                    when (currentDestination) {
                        AppDestinations.HOME -> HomeScreen(
                            onNavigateToControl = { currentDestination = AppDestinations.CONTROL }
                        )
                        AppDestinations.CONTROL -> ControlScreen()
                        AppDestinations.SETTINGS -> SettingsScreen(
                            onNavigateToColorAdjustment = { showColorAdjustment = true },
                            onRestartApp = onRestartApp
                        )
                    }
                }
            }
        }
    }
}

enum class AppDestinations(
    val label: String,
    val icon: Int,
) {
    HOME("首页", R.drawable.home_4_line),
    CONTROL("控制", R.drawable.remote_control),
    SETTINGS("设置", R.drawable.ic_settings),
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
fun CarControlAppPreview() {
    CarControlTheme {
        CarControlApp()
    }
}
