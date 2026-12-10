package org.openexhibit.launcher

import android.Manifest
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.grid.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

private val Palette = darkColorScheme(primary = Color(0xFFA5C8FF), secondary = Color(0xFF92D6C6),
    background = Color(0xFF101B24), surface = Color(0xFF16232E), surfaceVariant = Color(0xFF253544))

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent { MaterialTheme(colorScheme = Palette) { Launcher() } }
    }

    private fun hasFileAccess() = if (Build.VERSION.SDK_INT >= 30) Environment.isExternalStorageManager()
        else checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == android.content.pm.PackageManager.PERMISSION_GRANTED

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable private fun Launcher() {
        val library = remember { Library(this) }
        var games by remember { mutableStateOf(library.games()) }
        var tab by remember { mutableIntStateOf(0) }
        var access by remember { mutableStateOf(hasFileAccess()) }
        var coverRefresh by remember { mutableIntStateOf(0) }
        var error by remember { mutableStateOf<String?>(null) }
        var editing by remember { mutableStateOf<Game?>(null) }
        var coverTargetId by rememberSaveable { mutableStateOf<String?>(null) }
        var removing by remember { mutableStateOf<Game?>(null) }
        var selectedLog by remember { mutableStateOf<Game?>(games.firstOrNull()) }
        var log by remember { mutableStateOf("") }
        var busy by remember { mutableStateOf(false) }
        val scope = rememberCoroutineScope()
        val owner = LocalLifecycleOwner.current
        DisposableEffect(owner) {
            val observer = LifecycleEventObserver { _, event -> if (event == Lifecycle.Event.ON_RESUME) { access = hasFileAccess(); coverRefresh++ } }
            owner.lifecycle.addObserver(observer)
            onDispose { owner.lifecycle.removeObserver(observer) }
        }
        fun persist(items: List<Game>) {
            runCatching { library.save(items); games = items }.onFailure { error = it.message }
        }
        fun refreshLog(game: Game?) {
            selectedLog = game
            scope.launch {
                log = withContext(Dispatchers.IO) {
                    game?.let { val file = File(library.saves(it), "engine.log")
                        if (file.isFile) file.inputStream().use { stream ->
                            val skip = (file.length() - 256 * 1024).coerceAtLeast(0)
                            stream.channel.position(skip)
                            stream.readBytes().toString(Charsets.UTF_8)
                        } else "Журнал появится после первого запуска."
                    } ?: "В библиотеке пока нет игр."
                }
            }
        }
        LaunchedEffect(tab) { if (tab == 1) refreshLog(selectedLog ?: games.firstOrNull()) }
        val coverPicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
            val target = games.firstOrNull { it.id == coverTargetId }
            coverTargetId = null
            if (uri != null && target != null) {
                busy = true
                scope.launch {
                    runCatching { withContext(Dispatchers.IO) { library.importCover(target, uri) } }
                        .onSuccess { updated -> persist(games.map { if(it.id == updated.id) updated else it }) }
                        .onFailure { error = "Не удалось открыть обложку: ${it.message}" }
                    busy = false
                }
            }
        }
        fun resetCover(game: Game) {
            scope.launch {
                runCatching { withContext(Dispatchers.IO) { library.resetCover(game) } }
                    .onSuccess { updated -> persist(games.map { if(it.id == updated.id) updated else it }) }
                    .onFailure { error = it.message }
            }
        }
        val permissions = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { access = it }
        val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
            if (uri != null) {
                busy = true
                scope.launch {
                    runCatching { withContext(Dispatchers.IO) { library.add(library.folder(uri)) } }
                        .onSuccess { game ->
                            if (games.any { it.id == game.id }) error = "Эта игра уже добавлена."
                            else persist(games + game)
                        }.onFailure { error = it.message ?: "Не удалось добавить игру" }
                    busy = false
                }
            }
        }
        fun requestAccess() {
            if (Build.VERSION.SDK_INT >= 30) {
                runCatching { startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))) }
                    .onFailure { startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)) }
            } else permissions.launch(Manifest.permission.READ_EXTERNAL_STORAGE)
        }
        fun play(game: Game) {
            if (!access) { error = "Сначала разрешите доступ к файлам во вкладке «Настройки»."; return }
            busy = true
            scope.launch {
                runCatching { withContext(Dispatchers.IO) { library.validate(File(game.path)); library.saves(game) } }
                    .onSuccess { saves ->
                        val flags = (if (game.rule >= 0) 4 or game.rule else 0) or
                            (if (game.animation >= 0) 8 or (game.animation shl 1) else 0)
                        startActivity(Intent(this@MainActivity, GameActivity::class.java)
                            .putExtra("game", game.path).putExtra("saves", saves.absolutePath).putExtra("graphics", flags))
                    }.onFailure { error = it.message }
                busy = false
            }
        }
        Scaffold(
            topBar = { TopAppBar(title = { Column { Text("OpenEXhibit"); Text("Ваши истории · ваша библиотека", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.secondary) } }) },
            bottomBar = { NavigationBar {
                listOf("Библиотека" to Icons.Rounded.Home, "Журнал" to Icons.Rounded.List, "Настройки" to Icons.Rounded.Settings).forEachIndexed { index, item ->
                    NavigationBarItem(selected = tab == index, onClick = { tab = index }, icon = { Icon(item.second, null) }, label = { Text(item.first) })
                }
            } },
            floatingActionButton = { if (tab == 0) ExtendedFloatingActionButton(
                onClick = { if (!busy) { if (access) picker.launch(null) else requestAccess() } },
                icon = { Icon(Icons.Rounded.Add, null) }, text = { Text("Добавить игру") }) }
        ) { padding ->
            Column(Modifier.fillMaxSize().padding(padding)) {
                if (busy) LinearProgressIndicator(Modifier.fillMaxWidth())
                when (tab) {
                    0 -> if (games.isEmpty()) {
                        Column(Modifier.fillMaxSize().padding(32.dp), verticalArrangement = Arrangement.Center, horizontalAlignment = Alignment.CenterHorizontally) {
                            Icon(painterResource(R.drawable.flax_flower), null, modifier = Modifier.size(100.dp), tint = Color.Unspecified)
                            Spacer(Modifier.height(24.dp))
                            Text("История начинается здесь", style = MaterialTheme.typography.headlineSmall)
                            Spacer(Modifier.height(12.dp))
                            Text("Распакуйте игру на телефон и выберите её папку. Ресурсы остаются на своём месте, без копирования.", color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                    } else BoxWithConstraints(Modifier.fillMaxSize()) {
                        val count = if (maxWidth < 600.dp) 2 else if (maxWidth < 900.dp) 3 else 4
                        LazyVerticalGrid(columns = GridCells.Fixed(count), contentPadding = PaddingValues(12.dp, 12.dp, 12.dp, 100.dp), horizontalArrangement = Arrangement.spacedBy(12.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                            items(games, key = { it.id }) { game ->
                                GameCard(game, library, busy, access, coverRefresh,
                                    onPlay = { play(game) }, onEdit = { editing = game },
                                    onCover = { coverTargetId = game.id; coverPicker.launch(arrayOf("image/*")) },
                                    onResetCover = { resetCover(game) }, onRemove = { removing = game })
                            }
                        }
                    }
                    1 -> Column(Modifier.fillMaxSize().padding(16.dp)) {
                        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                            Text("Последний запуск", style = MaterialTheme.typography.titleLarge, modifier = Modifier.weight(1f))
                            IconButton(onClick = { refreshLog(selectedLog ?: games.firstOrNull()) }) { Icon(Icons.Rounded.Refresh, "Обновить журнал") }
                        }
                        Row(Modifier.fillMaxWidth().horizontalScrollCompat()) { games.forEach { game ->
                            FilterChip(selected = selectedLog?.id == game.id, onClick = { refreshLog(game) }, label = { Text(game.name) }, modifier = Modifier.padding(end = 8.dp))
                        } }
                        SelectionContainer(Modifier.weight(1f).verticalScroll(rememberScrollState())) { Text(log, style = MaterialTheme.typography.bodySmall) }
                    }
                    2 -> Column(Modifier.padding(24.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                        Text("Доступ к играм", style = MaterialTheme.typography.headlineSmall)
                        Text(if (access) "Доступ к файлам разрешён" else "Для запуска из выбранной папки нужен прямой доступ к файлам.")
                        OutlinedButton(onClick = { requestAccess() }) { Text("Настроить доступ") }
                        Text("Ресурсы не копируются и не удаляются. Сохранения и журнал каждой игры хранятся отдельно в данных приложения. Удаление приложения удалит эти сохранения.")
                        HorizontalDivider()
                        Text("О приложении", style = MaterialTheme.typography.titleLarge)
                        Text("OpenEXhibit 0.1.0 · Android\nИнтерфейс Jetpack Compose · движок SDL2\nARM64 · Android 9+\nСовместимость проверялась на Clear; другие ExHIBIT-игры могут требовать доработок.")
                        Text("Шрифт и перевод берутся из папки игры. Сохраните рядом с ресурсами OpenExHIBIT.ini и папку перевода.")
                    }
                }
            }
        }
        error?.let { message -> AlertDialog(onDismissRequest = { error = null }, title = { Text("OpenEXhibit") }, text = { Text(message) }, confirmButton = { TextButton(onClick = { error = null }) { Text("Понятно") } }) }
        removing?.let { game -> AlertDialog(onDismissRequest = { removing = null }, title = { Text("Убрать ${game.name}?") }, text = { Text("Папка игры и сохранения останутся на месте. Повторное добавление той же папки вернёт её профиль.") }, confirmButton = { TextButton(onClick = { persist(games.filterNot { it.id == game.id }); removing = null }) { Text("Убрать") } }, dismissButton = { TextButton(onClick = { removing = null }) { Text("Отмена") } }) }
        editing?.let { game -> GameSettings(game, onDismiss = { editing = null }, onSave = { updated -> persist(games.map { if(it.id == updated.id) updated else it }); editing = null }) }
    }
}

@Composable private fun Modifier.horizontalScrollCompat(): Modifier = this.then(Modifier.horizontalScroll(rememberScrollState()))

@Composable private fun GameSettings(game: Game, onDismiss: () -> Unit, onSave: (Game) -> Unit) {
    var name by remember(game.id) { mutableStateOf(game.name) }
    var rule by remember(game.id) { mutableIntStateOf(game.rule) }
    var animation by remember(game.id) { mutableIntStateOf(game.animation) }
    AlertDialog(onDismissRequest = onDismiss, title = { Text("Настройки игры") },
        text = { Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            OutlinedTextField(value = name, onValueChange = { name = it }, label = { Text("Название") }, singleLine = true)
            Text(game.path, style = MaterialTheme.typography.bodySmall)
            Text("Применяются при следующем запуске. INI игры остаётся без изменений.")
            Text("Переходы по маске Rule", style = MaterialTheme.typography.titleSmall)
            ModeOptions(rule) { rule = it }
            Text("Плавные перемещения и прозрачность", style = MaterialTheme.typography.titleSmall)
            ModeOptions(animation) { animation = it }
        } },
        confirmButton = { TextButton(enabled = name.isNotBlank(), onClick = { onSave(game.copy(name = name.trim(), rule = rule, animation = animation)) }) { Text("Сохранить") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } })
}
@Composable private fun ModeOptions(value: Int, onChange: (Int) -> Unit) {
    listOf(-1 to "Как в INI игры", 0 to "Оригинальный режим", 1 to "Современный режим").forEach { (mode, label) ->
        Row(verticalAlignment = Alignment.CenterVertically) { RadioButton(selected = value == mode, onClick = { onChange(mode) }); Text(label) }
    }
}

@Composable private fun GameCard(game: Game, library: Library, busy: Boolean, access: Boolean, coverRefresh: Int,
    onPlay: () -> Unit, onEdit: () -> Unit, onCover: () -> Unit, onResetCover: () -> Unit, onRemove: () -> Unit) {
    var menu by remember(game.id) { mutableStateOf(false) }
    val cover by produceState<android.graphics.Bitmap?>(initialValue = null, game.id, game.coverVersion, access, coverRefresh) {
        value = withContext(Dispatchers.IO) {
            try { library.loadCover(game) }
            catch (cancelled: kotlinx.coroutines.CancellationException) { throw cancelled }
            catch (_: Exception) { null }
        }
    }
    Card(onClick = onPlay, enabled = !busy, modifier = Modifier.fillMaxWidth()) {
        Box(Modifier.fillMaxWidth().aspectRatio(2f / 3f).background(Brush.linearGradient(listOf(Color(0xFF264D65), Color(0xFF273144)))), contentAlignment = Alignment.Center) {
            val bitmap = cover
            if (bitmap != null) Image(bitmap.asImageBitmap(), contentDescription = "Обложка ${game.name}", modifier = Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
            else Icon(painterResource(R.drawable.flax_flower), null, Modifier.fillMaxWidth(0.7f).aspectRatio(1f), tint = Color.Unspecified)
            Box(Modifier.fillMaxWidth().height(64.dp).align(Alignment.BottomCenter).background(Brush.verticalGradient(listOf(Color.Transparent, Color.Black.copy(alpha = 0.5f)))))
            Surface(Modifier.align(Alignment.BottomEnd).padding(10.dp), shape = MaterialTheme.shapes.extraLarge, color = MaterialTheme.colorScheme.primaryContainer) {
                Icon(Icons.Rounded.PlayArrow, "Играть", Modifier.padding(8.dp).size(22.dp))
            }
        }
        Row(Modifier.fillMaxWidth().heightIn(min = 64.dp).padding(start = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(game.name, style = MaterialTheme.typography.titleSmall, maxLines = 2, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
            Box {
                IconButton(onClick = { menu = true }, enabled = !busy) { Icon(Icons.Rounded.MoreVert, "Действия с ${game.name}") }
                DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                    DropdownMenuItem(text = { Text("Настройки игры") }, onClick = { menu = false; onEdit() })
                    DropdownMenuItem(text = { Text("Выбрать обложку") }, onClick = { menu = false; onCover() })
                    DropdownMenuItem(text = { Text("Сбросить обложку") }, onClick = { menu = false; onResetCover() })
                    HorizontalDivider()
                    DropdownMenuItem(text = { Text("Убрать из библиотеки") }, onClick = { menu = false; onRemove() })
                }
            }
        }
    }
}
