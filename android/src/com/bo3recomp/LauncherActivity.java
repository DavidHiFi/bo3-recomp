package com.bo3recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.PixelFormat;
import android.graphics.ColorFilter;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;

// The app's front door (the only icon), in the look of the game's own menu: black background with orange halftone dots, a flat section
// strip with the active one in orange, dark tiles. Play (Zombies / Multiplayer tiles), Account, Online (server + monthly rankings),
// Settings (a tile grid, one page per tile) and Install. A pad works too: L1 / R1 change section, the D-pad / stick move the focus,
// A selects, B goes back, L2 opens Discord, R2 YouTube. Languages: English (default), Spanish, Portuguese, Russian (launcher only).
// The games run in their own processes (ZombiesActivity / MultiplayerActivity); installer / driver screens are the existing activities.
public class LauncherActivity extends Activity {
    static final int BG = Color.rgb(5, 6, 8), ORANGE = Color.rgb(255, 104, 24), TEXT = Color.rgb(236, 238, 241), SUB = Color.rgb(150, 156, 165),
        OK = Color.rgb(76, 196, 120), ERR = Color.rgb(255, 120, 100), PANEL = Color.argb(232, 6, 8, 12), LINE = Color.argb(46, 255, 255, 255);
    static final String DISCORD_URL = "https://discord.gg/KK5T2fVcZy", YOUTUBE_URL = "https://www.youtube.com/@aritti";
    static final String[] LANGS = { "English", "Español", "Português", "Русский" }, LANG_CODES = { "en", "es", "pt", "ru" };
    static final String[] TAB_KEYS = { "PLAY", "ACCOUNT", "ONLINE", "SETTINGS", "INSTALL" };

    final Handler ui = new Handler(Looper.getMainLooper());
    LinearLayout tabBar, body;
    ScrollView scroll;
    TextView serverChip, whoChip;
    int tab, settingsPage = -1, lang;
    boolean home = true;          // the home screen (HomeScreen) is what the launcher opens on; the tabs are its other screens
    HomeScreen homeScreen;
    View dotsView;
    volatile int latencyMs = -1;
    // server state (background thread -> UI)
    volatile String serverText = "...";
    volatile int serverColor = SUB;
    volatile int players = -1, games = -1;
    volatile int boardState = 0;   // 0 loading, 1 ok, 2 not available
    volatile List<String[]> boardMp = new ArrayList<>(), boardZm = new ArrayList<>();
    boolean running;

    // ---- translations: English first; Spanish, Portuguese, Russian by the English text
    static final String[][] TR = {
        { "HOME", "INICIO", "INÍCIO", "ГЛАВНАЯ" },
        { "Connected", "Conectado", "Conectado", "Подключено" },
        { "Latency", "Latencia", "Latência", "Задержка" },
        { "ZOMBIES", "ZOMBIS", "ZUMBIS", "ЗОМБИ" },
        { "No server (build without online)", "Sin servidor (versión sin online)", "Sem servidor (versão sem online)", "Нет сервера (версия без онлайна)" },
        { "Online (", "En línea (", "Online (", "Онлайн (" },
        { "No connection", "Sin conexión", "Sem conexão", "Нет соединения" },
        { "Unavailable (", "No disponible (", "Indisponível (", "Недоступно (" },
        { "No account", "Sin cuenta", "Sem conta", "Без аккаунта" },
        { "Not signed in", "Sin iniciar sesión", "Sem login", "Вы не вошли" },
        { "This link has not been set yet.", "Este enlace todavía no está configurado.", "Este link ainda não foi configurado.", "Эта ссылка ещё не задана." },
        { "The game is not installed yet", "Falta instalar el juego", "O jogo ainda não está instalado", "Игра ещё не установлена" },
        { "Done once: pick the files of your own copy of Black Ops III and they are converted.", "Se hace una sola vez: elegís los archivos de tu copia de Black Ops III y se convierten.", "Feito uma vez: escolha os arquivos da sua cópia de Black Ops III e eles são convertidos.", "Делается один раз: выберите файлы своей копии Black Ops III, и они будут преобразованы." },
        { "Install now", "Instalar ahora", "Instalar agora", "Установить" },
        { "Co-op, 1 to 4 players", "Cooperativo, 1 a 4 jugadores", "Cooperativo, 1 a 4 jogadores", "Кооператив, 1–4 игрока" },
        { "MULTIPLAYER", "MULTIJUGADOR", "MULTIJOGADOR", "МУЛЬТИПЛЕЕР" },
        { "Public matches, custom games, freerun", "Partidas públicas, personalizadas, freerun", "Partidas públicas, personalizadas, freerun", "Общие матчи, пользовательские игры, фриран" },
        { "Click or A to play  ·  Q / E or L1 / R1 change section  ·  L2 Discord  ·  R2 YouTube  ·  Esc closes", "Click o A para jugar  ·  Q / E o L1 / R1 cambian de sección  ·  L2 Discord  ·  R2 YouTube  ·  Esc cierra", "Clique ou A para jogar  ·  Q / E ou L1 / R1 mudam de seção  ·  L2 Discord  ·  R2 YouTube  ·  Esc fecha", "Клик или A — играть  ·  Q / E или L1 / R1 — раздел  ·  L2 Discord  ·  R2 YouTube  ·  Esc — закрыть" },
        { "Your name in the game. Your progress is saved in the cloud.", "Tu nombre en el juego. Tu progreso se guarda en la nube.", "Seu nome no jogo. Seu progresso fica salvo na nuvem.", "Ваше имя в игре. Прогресс хранится в облаке." },
        { "With an account you play online and your progress is saved in the cloud. The username is your name in the game.", "Con una cuenta jugás online y se guarda tu progreso en la nube. El nombre de usuario es tu nombre en el juego.", "Com uma conta você joga online e seu progresso fica salvo na nuvem. O nome de usuário é o seu nome no jogo.", "С аккаунтом вы играете онлайн, и прогресс хранится в облаке. Имя пользователя — ваше имя в игре." },
        { "This version has no online server.", "Esta versión no tiene servidor online.", "Esta versão não tem servidor online.", "В этой версии нет онлайн-сервера." },
        { "Signed out", "Sesión cerrada", "Sessão encerrada", "Вы вышли" },
        { "Playing without an account", "Jugás sin cuenta", "Jogando sem conta", "Игра без аккаунта" },
        { "Signed in", "Sesión iniciada", "Sessão iniciada", "Вы вошли" },
        { "Switch account / sign out", "Cambiar de cuenta / cerrar sesión", "Trocar de conta / sair", "Сменить аккаунт / выйти" },
        { "Sign in", "Iniciar sesión", "Entrar", "Войти" },
        { "Create account", "Crear cuenta", "Criar conta", "Создать аккаунт" },
        { "Play without an account", "Jugar sin cuenta", "Jogar sem conta", "Играть без аккаунта" },
        { "Statistics of this device", "Estadísticas de este equipo", "Estatísticas deste dispositivo", "Статистика этого устройства" },
        { "Time in Zombies", "Tiempo en Zombies", "Tempo em Zombies", "Время в Zombies" },
        { "Time in Multiplayer", "Tiempo en Multijugador", "Tempo em Multijogador", "Время в мультиплеере" },
        { "Times you opened Zombies", "Veces que abriste Zombies", "Vezes que abriu Zombies", "Запусков Zombies" },
        { "Times you opened Multiplayer", "Veces que abriste Multijugador", "Vezes que abriu o Multijogador", "Запусков мультиплеера" },
        { "Last 30 days · online games only", "Últimos 30 días · solo partidas online", "Últimos 30 dias · só partidas online", "Последние 30 дней · только онлайн-игры" },
        { "Loading...", "Cargando...", "Carregando...", "Загрузка..." },
        { "The ranking is not available on this server yet.", "El ranking todavía no esta disponible en este servidor.", "O ranking ainda não está disponível neste servidor.", "Рейтинг на этом сервере пока недоступен." },
        { "No results yet. Play online to appear here.", "Todavía no hay resultados. Jugá online para aparecer acá.", "Ainda não há resultados. Jogue online para aparecer aqui.", "Пока нет результатов. Играйте онлайн, чтобы появиться здесь." },
        { "Account", "Cuenta", "Conta", "Аккаунт" },
        { "Server", "Servidor", "Servidor", "Сервер" },
        { "Players online", "Jugadores en línea", "Jogadores online", "Игроков онлайн" },
        { "Open games", "Juegos abiertos", "Jogos abertos", "Открытых игр" },
        { "Most kills · Multiplayer", "Más bajas · Multijugador", "Mais abates · Multijogador", "Наибольше убийств · Мультиплеер" },
        { "kills", "bajas", "abates", "убийств" },
        { "Highest round · Zombies", "Ronda más alta · Zombies", "Maior rodada · Zombies", "Лучший раунд · Zombies" },
        { "round", "ronda", "rodada", "раунд" },
        { "Refresh", "Actualizar", "Atualizar", "Обновить" },
        { "Resolution, FPS limit, fullscreen", "Resolución, límite de FPS, pantalla completa", "Resolução, limite de FPS, tela cheia", "Разрешение, лимит FPS, полный экран" },
        { "PERFORMANCE", "RENDIMIENTO", "DESEMPENHO", "ПРОИЗВОДИТЕЛЬНОСТЬ" },
        { "Shadows, light shaders, FPS counter", "Sombras, shaders livianos, contador", "Sombras, shaders leves, contador de FPS", "Тени, лёгкие шейдеры, счётчик FPS" },
        { "CONTROLS", "CONTROLES", "CONTROLES", "УПРАВЛЕНИЕ" },
        { "Controller buttons", "Botones del mando", "Botões do controle", "Кнопки геймпада" },
        { "LANGUAGE", "IDIOMA", "IDIOMA", "ЯЗЫК" },
        { "Language of this launcher (not of the game)", "Idioma de este lanzador (no del juego)", "Idioma deste launcher (não do jogo)", "Язык лаунчера (не игры)" },
        { "Changes apply the next time you open the game (inside it they change with F1).", "Los cambios se aplican la próxima vez que abras el juego (también se cambian dentro, con F1).", "As mudanças valem na próxima vez que abrir o jogo (dentro dele mudam com F1).", "Изменения применятся при следующем запуске игры (внутри игры — клавиша F1)." },
        { "< Back", "< Atrás", "< Voltar", "< Назад" },
        { "Internal resolution", "Resolución interna", "Resolução interna", "Внутреннее разрешение" },
        { "FPS limit", "Límite de FPS", "Limite de FPS", "Лимит FPS" },
        { "Fullscreen", "Pantalla completa", "Tela cheia", "Полный экран" },
        { "No", "No", "Não", "Нет" },
        { "Yes", "Sí", "Sim", "Да" },
        { "Shadows", "Sombras", "Sombras", "Тени" },
        { "Distant models", "Modelos lejanos", "Modelos distantes", "Дальние модели" },
        { "Safe area: 100% = HUD at the screen edges, lower = further in. At the next game start.", "Zona segura: 100% = HUD pegado a los bordes, menos = más adentro. Al reiniciar el juego.", "Área segura: 100% = HUD nas bordas, menos = mais para dentro. Ao reiniciar o jogo.", "Безопасная зона: 100% = HUD у краёв, меньше = дальше от краёв. После перезапуска игры." },
        { "Simplified", "Simplificados", "Simplificados", "Упрощённые" },
        { "Simplified: far objects use their low-detail versions sooner (fewer vertices, a bit more FPS).", "Simplificados: los objetos lejanos usan antes sus versiones de menos detalle (menos vértices, algo más de FPS).", "Simplificados: objetos distantes usam antes as versões de menos detalhe (menos vértices, um pouco mais de FPS).", "Упрощённые: дальние объекты раньше переходят на модели с меньшей детализацией (меньше вершин, чуть больше FPS)." },
        { "Low (faster)", "Bajas (más rápido)", "Baixas (mais rápido)", "Низкие (быстрее)" },
        { "High", "Altas", "Altas", "Высокие" },
        { "Intro video", "Video de introducción", "Vídeo de introdução", "Вступительное видео" },
        { "Play", "Reproducir", "Reproduzir", "Показывать" },
        { "Skip", "Omitir", "Pular", "Пропускать" },
        { "Lower the FPS when idle (no input for)", "Bajar los FPS sin actividad (sin tocar nada por)", "Reduzir FPS sem atividade (sem tocar por)", "Снижать FPS при бездействии" },
        { "FPS when idle", "FPS sin actividad", "FPS sem atividade", "FPS при бездействии" },
        { "Shader loading", "Carga de shaders", "Carregamento de shaders", "Загрузка шейдеров" },
        { "Dynamic (as you play)", "Dinámica (mientras jugás)", "Dinâmico (enquanto joga)", "Динамическая (во время игры)" },
        { "Preload (before the match)", "Precarga (antes de la partida)", "Pré-carga (antes da partida)", "Предзагрузка (перед матчем)" },
        { "Share shaders", "Compartir shaders", "Compartilhar shaders", "Делиться шейдерами" },
        { "Share and receive", "Enviar y recibir", "Enviar e receber", "Отправлять и получать" },
        { "Receive only", "Solo recibir", "Só receber", "Только получать" },
        { "Dynamic resolution", "Resolución dinámica", "Resolução dinâmica", "Динамическое разрешение" },
        { "Hold ~30 FPS", "Mantener ~30 FPS", "Manter ~30 FPS", "Держать ~30 FPS" },
        { "Off (fastest)", "Apagadas (lo más rápido)", "Desligadas (mais rápido)", "Выкл (быстрее всего)" },
        { "Light shaders (weak GPUs)", "Shaders livianos (GPUs débiles)", "Shaders leves (GPUs fracas)", "Лёгкие шейдеры (слабые GPU)" },
        { "Off", "Apagado", "Desligado", "Выкл" },
        { "On", "Encendido", "Ligado", "Вкл" },
        { "FPS counter", "Contador de FPS", "Contador de FPS", "Счётчик FPS" },
        { "Detailed", "Detallado", "Detalhado", "Подробный" },
        { "Controller: A/B and X/Y buttons", "Mando: botones A/B y X/Y", "Controle: botões A/B e X/Y", "Геймпад: кнопки A/B и X/Y" },
        { "Normal", "Normal", "Normal", "Обычные" },
        { "Swapped", "Invertidos", "Trocados", "Поменяны" },
        { "On-screen controller", "Mando en pantalla", "Controle na tela", "Сенсорный геймпад" },
        { "Automatic", "Automático", "Automático", "Авто" },
        { "Always", "Siempre", "Sempre", "Всегда" },
        { "Launcher language", "Idioma del lanzador", "Idioma do launcher", "Язык лаунчера" },
        { "Game installed", "Juego instalado", "Jogo instalado", "Игра установлена" },
        { "Not installed yet", "Falta instalar", "Ainda não instalado", "Ещё не установлена" },
        { "installed", "instalado", "instalado", "установлено" },
        { "missing", "falta", "falta", "отсутствует" },
        { "Actions", "Acciones", "Ações", "Действия" },
        { "Repair or reinstall", "Reparar o reinstalar", "Reparar ou reinstalar", "Исправить или переустановить" },
        { "Install", "Instalar", "Instalar", "Установить" },
        { "To reinstall, delete the extracted/ folder and open the game.", "Para reinstalar, borrá la carpeta extracted/ y abrí el juego.", "Para reinstalar, apague a pasta extracted/ e abra o jogo.", "Чтобы переустановить, удалите папку extracted/ и запустите игру." },
        { "About", "Acerca de", "Sobre", "О программе" },
        { "Data folder", "Carpeta de datos", "Pasta de dados", "Папка данных" },
        { "Free space", "Espacio libre", "Espaço livre", "Свободно места" },
        { "PLAY", "JUGAR", "JOGAR", "ИГРАТЬ" },
        { "ACCOUNT", "CUENTA", "CONTA", "АККАУНТ" },
        { "ONLINE", "ONLINE", "ONLINE", "ОНЛАЙН" },
        { "SETTINGS", "AJUSTES", "AJUSTES", "НАСТРОЙКИ" },
        { "INSTALL", "INSTALACIÓN", "INSTALAÇÃO", "УСТАНОВКА" },
        { "VIDEO", "VIDEO", "VÍDEO", "ВИДЕО" },
        { "Base game (multiplayer)", "Juego base (multijugador)", "Jogo base (multijogador)", "Базовая игра (мультиплеер)" },
        { "Base game (zombies)", "Juego base (zombies)", "Jogo base (zombies)", "Базовая игра (zombies)" },
        { "Title update (multiplayer)", "Actualización del título (multijugador)", "Atualização do título (multijogador)", "Обновление игры (мультиплеер)" },
        { "Title update (zombies)", "Actualización del título (zombies)", "Atualização do título (zombies)", "Обновление игры (zombies)" },
        { "Video driver", "Driver de video", "Driver de vídeo", "Видеодрайвер" },
        { "Phone's", "Del teléfono", "Do telefone", "Системный" },
        { "Change the driver", "Cambiar el driver", "Trocar o driver", "Сменить драйвер" },
        { "Back to the normal setup", "Volver a la configuración normal", "Voltar à configuração normal", "Вернуть обычные настройки" },
        { "Automatic recovery", "Recuperación automática", "Recuperação automática", "Автовосстановление" },
        { "level %d of %d", "nivel %d de %d", "nível %d de %d", "уровень %d из %d" },
        { "Last start", "Último arranque", "Última inicialização", "Последний запуск" },
        { "did not show a picture", "no llegó a mostrar imagen", "não chegou a mostrar imagem", "не показал изображение" },
        { "On-screen controls", "Controles en pantalla", "Controles na tela", "Экранное управление" },
        { "Hidden", "Ocultos", "Ocultos", "Скрыто" },
        { "Visible", "Visibles", "Visíveis", "Видимо" },
        { "Touch controls", "Controles táctiles", "Controles de toque", "Сенсорное управление" },
        { "Size", "Tamaño", "Tamanho", "Размер" },
        { "Small", "Pequeño", "Pequeno", "Малый" },
        { "Large", "Grande", "Grande", "Большой" },
        { "Very large", "Muy grande", "Muito grande", "Очень большой" },
        { "Vibration on button press", "Vibración al tocar un botón", "Vibração ao tocar um botão", "Вибрация при нажатии" },
        { "Soft", "Suave", "Suave", "Слабая" },
        { "Strong", "Fuerte", "Forte", "Сильная" },
        { "Hide by themselves after 5 seconds idle", "Ocultarse solos a los 5 segundos sin tocar", "Ocultar sozinhos após 5 segundos sem tocar", "Скрывать через 5 секунд бездействия" },
        { "With a controller connected the on-screen controls hide by themselves. The layout of each button is edited inside the game (OPTIONS).", "Con un mando conectado, los controles en pantalla se ocultan solos. El diseño y la posición de cada botón se editan dentro del juego (OPCIONES).", "Com um controle conectado, os controles na tela se ocultam sozinhos. O layout de cada botão é editado dentro do jogo (OPÇÕES).", "При подключённом геймпаде экранное управление скрывается само. Расположение кнопок меняется в игре (ОПЦИИ)." },
        { "Error reports", "Informes de errores", "Relatórios de erros", "Отчёты об ошибках" },
        { "If the game fails, the log is sent to the developers (phone model and log, no passwords or emails).", "Si el juego falla, se envía el registro a los desarrolladores (modelo del teléfono y registro, sin contraseñas ni correos).", "Se o jogo falhar, o registro é enviado aos desenvolvedores (modelo do telefone e registro, sem senhas nem e-mails).", "Если игра вылетит, журнал отправляется разработчикам (модель телефона и журнал, без паролей и почты)." },
        { "Don't send", "No enviar", "Não enviar", "Не отправлять" },
        { "Send", "Enviar", "Enviar", "Отправлять" },
        { "How to play online", "Cómo jugar online", "Como jogar online", "Как играть онлайн" },
        { "1. Sign in in the Account section.\n2. Open Zombies or Multiplayer.\n3. In the game menu pick \"Play online\" or \"Find a match\". Another player who is signed in shows up by itself.", "1. Iniciá sesión en la sección Cuenta.\n2. Abrí Zombies o Multijugador.\n3. En el menú del juego elegí \"Jugar online\" o \"Buscar partida\". Otro jugador con la cuenta iniciada aparece solo.", "1. Entre na seção Conta.\n2. Abra Zombies ou Multijogador.\n3. No menu do jogo escolha \"Jogar online\" ou \"Buscar partida\". Outro jogador com a conta iniciada aparece sozinho.", "1. Войдите в разделе «Аккаунт».\n2. Запустите Zombies или мультиплеер.\n3. В меню игры выберите «Играть онлайн» или «Найти матч». Другой вошедший игрок появится сам." },
        { "Username", "Nombre de usuario", "Nome de usuário", "Имя пользователя" },
        { "Password", "Contraseña", "Senha", "Пароль" },
        { "Repeat password", "Repetir contraseña", "Repetir senha", "Повторите пароль" },
        { "Email (to recover the password)", "Email (para recuperar la contraseña)", "E-mail (para recuperar a senha)", "Email (для восстановления пароля)" },
        { "Enter", "Entrar", "Entrar", "Войти" },
        { "Cancel", "Cancelar", "Cancelar", "Отмена" },
        { "Create", "Crear", "Criar", "Создать" },
        { "Forgot my password", "Olvidé mi contraseña", "Esqueci minha senha", "Забыл пароль" },
        { "It is done from the game: when you open it, on the account screen, choose \"Forgot my password\".", "Se hace desde el juego: al abrirlo, en la pantalla de cuenta, elegí \"Olvidé mi contraseña\".", "Faz-se pelo jogo: ao abri-lo, na tela da conta, escolha \"Esqueci minha senha\".", "Это делается в игре: при запуске на экране аккаунта выберите «Забыл пароль»." },
        { "Sign out", "Salir", "Sair", "Выйти" },
        { "Wrong username or password.", "Usuario o contraseña incorrectos.", "Usuário ou senha incorretos.", "Неверное имя или пароль." },
        { "No connection.", "Sin conexión.", "Sem conexão.", "Нет соединения." },
        { "Invalid email.", "Email inválido.", "E-mail inválido.", "Неверный email." },
        { "The passwords do not match.", "Las contraseñas no coinciden.", "As senhas não coincidem.", "Пароли не совпадают." },
        { "The password needs at least 6 characters.", "La contraseña tiene que tener al menos 6 caracteres.", "A senha precisa ter pelo menos 6 caracteres.", "Пароль должен быть не короче 6 символов." },
        { "Invalid name: 3 to 15 characters, only letters, numbers and _.", "Nombre inválido: entre 3 y 15 caracteres, solo letras, números y _.", "Nome inválido: de 3 a 15 caracteres, só letras, números e _.", "Неверное имя: 3–15 символов, только буквы, цифры и _." },
        { "Could not sign in, try again.", "No se pudo iniciar sesión, probá de nuevo.", "Não foi possível entrar, tente de novo.", "Не удалось войти, попробуйте снова." },
        { "First the game has to be installed.", "Primero hay que instalar el juego.", "Primeiro é preciso instalar o jogo.", "Сначала нужно установить игру." },
        { "Occupied by the game", "Ocupado por el juego", "Ocupado pelo jogo", "Занято игрой" },
        { "Version", "Versión", "Versão", "Версия" },
        { "Phone", "Teléfono", "Telefone", "Телефон" },
        { "Space", "Espacio", "Espaço", "Место" },
        { "Changes apply the next time you open the game.", "Los cambios se aplican la próxima vez que abras el juego.", "As mudanças valem na próxima vez que abrir o jogo.", "Изменения применяются при следующем запуске игры." },
        { "Statistics of this phone", "Estadísticas de este teléfono", "Estatísticas deste telefone", "Статистика этого телефона" },
        { "Back to the previous screen", "Volver", "Voltar", "Назад" },
        { "Resolution, FPS limit", "Resolución, límite de FPS", "Resolução, limite de FPS", "Разрешение, лимит FPS" },

        { "OPTIONS", "OPCIONES", "OPÇÕES", "ОПЦИИ" },
        { "SYSTEM", "SISTEMA", "SISTEMA", "СИСТЕМА" },
        { "Lower = more FPS. 100% is the console's.", "Más baja = más FPS. 100% es la de la consola.", "Mais baixa = mais FPS. 100% é a do console.", "Ниже — больше FPS. 100% — как на консоли." },
        { "The game's speed does not change.", "La velocidad del juego no cambia.", "A velocidade do jogo não muda.", "Скорость игры не меняется." },
        { "High: full resolution. Low: more FPS.", "Altas: a resolución completa. Bajas: más FPS.", "Altas: resolução total. Baixas: mais FPS.", "Высокие: полное разрешение. Низкие: больше FPS." },
        { "Light shaders", "Shaders livianos", "Shaders leves", "Лёгкие шейдеры" },
        { "More FPS on weak GPUs; some effects may show dots. At the next game start", "Más FPS en GPUs débiles; algún efecto puede verse con puntos. Al reiniciar el juego", "Mais FPS em GPUs fracas; algum efeito pode aparecer com pontos. Ao reiniciar o jogo", "Больше FPS на слабых GPU; некоторые эффекты могут быть в точках. После перезапуска игры" },
        { "Virtual controller", "Mando virtual", "Controle virtual", "Виртуальный геймпад" },
        { "On-screen controls to play without a controller", "Controles en pantalla para jugar sin mando", "Controles na tela para jogar sem controle", "Экранное управление для игры без геймпада" },
        { "Controls layout", "Diseño de los controles", "Layout dos controles", "Раскладка управления" },
        { "Competitive: the left half moves, the right half aims by swiping.", "Competitivo: la mitad izquierda mueve, la derecha apunta deslizando.", "Competitivo: a metade esquerda move, a direita mira deslizando.", "Соревновательная: левая половина — движение, правая — прицел свайпом." },
        { "Classic", "Clásico", "Clássico", "Классическая" },
        { "Competitive", "Competitivo", "Competitivo", "Соревновательная" },
        { "Custom", "Personalizado", "Personalizado", "Своя" },
        { "Aim sensitivity", "Sensibilidad al apuntar", "Sensibilidade da mira", "Чувствительность прицела" },
        { "Low", "Baja", "Baixa", "Низкая" },
        { "Medium", "Media", "Média", "Средняя" },
        { "Very high", "Muy alta", "Muito alta", "Очень высокая" },
        { "Opacity", "Opacidad", "Opacidade", "Непрозрачность" },
        { "Move and resize the buttons", "Mover y cambiar el tamaño de los botones", "Mover e redimensionar os botões", "Двигать и менять размер кнопок" },
        { "Send error logs", "Enviar registros de errores", "Enviar registros de erros", "Отправлять журналы ошибок" },
        { "When the game fails, to help fix it", "Cuando el juego falla, para ayudar a arreglarlo", "Quando o jogo falha, para ajudar a corrigir", "Когда игра вылетает, чтобы помочь исправить" },
        { "Done", "Listo", "Pronto", "Готово" },
        { "offline", "offline", "offline", "офлайн" },
        { "players", "jugadores", "jogadores", "игроков" },
    };

    String t(String en) { return tr(lang, en); }

    static String tr(int lang, String en) {
        if (lang <= 0 || lang > 3) return en;
        for (String[] r : TR) if (r[0].equals(en)) return r[lang];
        return en;
    }

    // the launcher's language (bo3recomp.ini [launcher] launcher_language; the phone's language when it was never set): also used by the in-game options
    static int langOf(Context c) {
        String lc = "";
        try {
            for (String l : new String(Files.readAllBytes(new File(Installer.dataDir(c), "bo3recomp.ini").toPath()), StandardCharsets.UTF_8).split("\n"))
                if (l.startsWith("launcher_language=")) lc = l.substring(18).trim();
        } catch (Exception ignored) { }
        if (lc.isEmpty()) lc = java.util.Locale.getDefault().getLanguage();
        for (int i = 0; i < LANG_CODES.length; i++) if (LANG_CODES[i].equals(lc)) return i;
        return 0;
    }

    // ---- small helpers
    int dp(float v) { return (int) (v * getResources().getDisplayMetrics().density + 0.5f); }
    boolean wide() { return getResources().getDisplayMetrics().widthPixels >= dp(600); }

    // a dark flat panel; mark = the orange tick on its top left
    static class PanelDrawable extends Drawable {
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float r, stroke;
        final int fill, line;
        final boolean mark, focusRing;
        boolean focused;
        PanelDrawable(float r, float stroke, int fill, int line, boolean mark, boolean focusRing) { this.r = r; this.stroke = stroke; this.fill = fill; this.line = line; this.mark = mark; this.focusRing = focusRing; }
        @Override public void draw(Canvas c) {
            RectF b = new RectF(getBounds());
            float cut = Math.min(Math.min(b.width(), b.height()) * 0.10f, stroke * 14);
            Path sh = new Path();
            sh.moveTo(b.left + cut, b.top); sh.lineTo(b.right, b.top); sh.lineTo(b.right, b.bottom - cut); sh.lineTo(b.right - cut, b.bottom);
            sh.lineTo(b.left, b.bottom); sh.lineTo(b.left, b.top + cut); sh.close();
            p.setStyle(Paint.Style.FILL);
            p.setColor(fill);
            c.drawPath(sh, p);
            p.setColor(Color.argb(12, 255, 255, 255));
            c.drawPath(sh, p);
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeJoin(Paint.Join.ROUND);
            p.setStrokeWidth(stroke * 1.4f);
            p.setColor(focusRing && focused ? Color.rgb(255, 150, 50) : Color.argb(130, 255, 104, 24));
            c.drawPath(sh, p);
            if (mark) { p.setStyle(Paint.Style.FILL); p.setColor(ORANGE); c.drawRect(b.left + cut, b.top, b.left + cut + stroke * 40, b.top + stroke * 3, p); }
        }
        @Override public void setAlpha(int a) { }
        @Override public void setColorFilter(ColorFilter f) { }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    // a solid pill / rounded rectangle that shows an orange ring while it has the focus
    static class SolidDrawable extends Drawable {
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float r, ring;
        final int color, stroke;
        boolean focused;
        SolidDrawable(float r, int color, int stroke, float ring) { this.r = r; this.color = color; this.stroke = stroke; this.ring = ring; }
        @Override public void draw(Canvas c) {
            RectF b = new RectF(getBounds());
            boolean pill = r < 0;
            float rr = pill ? b.height() / 2 : r;
            float cut = Math.min(b.height() * 0.22f, ring * 4);
            Path sh = new Path();
            if (!pill) {
                sh.moveTo(b.left + cut, b.top); sh.lineTo(b.right, b.top); sh.lineTo(b.right, b.bottom - cut); sh.lineTo(b.right - cut, b.bottom);
                sh.lineTo(b.left, b.bottom); sh.lineTo(b.left, b.top + cut); sh.close();
            }
            p.setStyle(Paint.Style.FILL);
            p.setColor(color);
            if (pill) c.drawRoundRect(b, rr, rr, p); else c.drawPath(sh, p);
            if (stroke != 0) {
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(ring / 2); p.setColor(stroke); p.setStrokeJoin(Paint.Join.ROUND);
                RectF in = new RectF(b); in.inset(ring / 4, ring / 4);
                if (pill) c.drawRoundRect(in, rr, rr, p); else c.drawPath(sh, p);
            }
            if (focused) {
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(ring); p.setColor(Color.rgb(255, 150, 50));
                RectF o = new RectF(b); o.inset(ring / 2, ring / 2);
                if (pill) c.drawRoundRect(o, rr, rr, p); else c.drawPath(sh, p);
            }
        }
        @Override public void setAlpha(int a) { }
        @Override public void setColorFilter(ColorFilter f) { }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    // the background: black with orange halftone dots in concentric rings around two corners
    static class DotsView extends View {
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float k;
        DotsView(Context c) { super(c); k = c.getResources().getDisplayMetrics().density; }
        void field(Canvas cv, float fx, float fy, float maxR, float baseDot, int alpha) {
            float step = 28 * k;
            int w = getWidth(), h = getHeight();
            for (float rr = step * 2.4f; rr < maxR; rr += step) {
                float fall = 1f - rr / maxR;
                int n = Math.max(8, (int) (2 * Math.PI * rr / (step * 0.95f)));
                float dot = Math.min(baseDot * (0.12f + 0.88f * fall * fall), (float) (2 * Math.PI * rr / n * 0.36f));
                if (dot < 0.7f * k) continue;
                int al = (int) Math.max(0, Math.min(255, alpha * (0.30f + 0.70f * fall)));
                p.setColor(Color.argb(al, 220, 87, 20));
                float off = (((int) (rr / step)) & 1) != 0 ? (float) Math.PI / n : 0f;
                for (int i = 0; i < n; i++) {
                    double a = i * 2 * Math.PI / n + off;
                    float px = fx + (float) Math.cos(a) * rr, py = fy + (float) Math.sin(a) * rr;
                    if (px < -dot || py < -dot || px > w + dot || py > h + dot) continue;
                    cv.drawCircle(px, py, dot, p);
                }
            }
        }
        @Override protected void onDraw(Canvas c) {
            c.drawColor(BG);
            float m = Math.max(getWidth(), getHeight());
            field(c, getWidth() * 0.97f, getHeight() * 0.02f, m * 1.05f, 8.5f * k, 150);
            field(c, getWidth() * 0.03f, getHeight() * 1.02f, m * 0.62f, 6f * k, 95);
        }
    }

    // a tile: dark panel, halftone art (a color) or an icon, the name top left (modes) or bottom left (settings), orange lines when hovered / focused
    static final int IC_NONE = -1, IC_VIDEO = 0, IC_PERF = 1, IC_PAD = 2, IC_LANG = 3, IC_DRIVER = 4, IC_REPORT = 5;
    class TileView extends View {
        final String title, sub;
        final int art, icon;   // art: halftone color or 0
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG), tp = new Paint(Paint.ANTI_ALIAS_FLAG);
        boolean big;
        TileView(String title, String sub, int art, int icon, boolean big, Runnable onClick) {
            super(LauncherActivity.this);
            this.title = title; this.sub = sub; this.art = art; this.icon = icon; this.big = big;
            setFocusable(true);
            setDefaultFocusHighlightEnabled(false);
            setClickable(true);
            setOnClickListener(v -> onClick.run());
            tp.setTypeface(Typeface.DEFAULT_BOLD);
        }
        void dots(Canvas c, float w, float h) {
            float k = getResources().getDisplayMetrics().density, step = 11 * k, maxR = (float) Math.sqrt(w * w + h * h) * 1.02f, base = 4.2f * k;
            c.save();
            c.clipRect(1, 1, w - 1, h - 1);
            for (float rr = step * 2.2f; rr < maxR; rr += step) {
                float fall = 1f - rr / maxR;
                int n = Math.max(8, (int) (2 * Math.PI * rr / (step * 0.95f)));
                float dot = Math.min(base * (0.14f + 0.86f * fall * fall), (float) (2 * Math.PI * rr / n * 0.36f));
                if (dot < 0.7f * k) continue;
                float boost = (isPressed() || isFocused() ? 1.3f : 1f) * (0.35f + 0.65f * fall);
                p.setColor(Color.argb((int) Math.min(255, 255 * boost), Color.red(art), Color.green(art), Color.blue(art)));
                float off = (((int) (rr / step)) & 1) != 0 ? (float) Math.PI / n : 0f;
                for (int i = 0; i < n; i++) {
                    double a = i * 2 * Math.PI / n + off;
                    float px = w + (float) Math.cos(a) * rr, py = h + (float) Math.sin(a) * rr;
                    if (px + dot < 0 || px - dot > w || py + dot < 0 || py - dot > h) continue;
                    c.drawCircle(px, py, dot, p);
                }
            }
            c.restore();
        }
        void line(Canvas c, float x0, float y0, float x1, float y1, float t, int col) { p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(t); p.setColor(col); c.drawLine(x0, y0, x1, y1, p); }
        void ring(Canvas c, float cx, float cy, float r, float t, int col) { p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(t); p.setColor(col); c.drawCircle(cx, cy, r, p); }
        void drawIcon(Canvas c, float cx, float cy, float s, int col) {
            float t = Math.max(dp(2), s * 0.045f);
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(t); p.setColor(col);
            switch (icon) {
                case IC_VIDEO:
                    c.drawRoundRect(cx - s * .46f, cy - s * .34f, cx + s * .46f, cy + s * .24f, dp(4), dp(4), p);
                    line(c, cx - s * .14f, cy + s * .42f, cx + s * .14f, cy + s * .42f, t, col); line(c, cx, cy + s * .24f, cx, cy + s * .42f, t, col);
                    break;
                case IC_PERF:
                    ring(c, cx, cy, s * .4f, t, col); line(c, cx, cy + s * .04f, cx + s * .22f, cy - s * .22f, t * 1.4f, col); ring(c, cx, cy + s * .04f, s * .05f, t, col);
                    break;
                case IC_PAD:
                    c.drawRoundRect(cx - s * .5f, cy - s * .26f, cx + s * .5f, cy + s * .26f, s * .22f, s * .22f, p);
                    line(c, cx - s * .3f, cy - s * .1f, cx - s * .3f, cy + s * .1f, t, col); line(c, cx - s * .4f, cy, cx - s * .2f, cy, t, col);
                    ring(c, cx + s * .21f, cy - s * .05f, s * .05f, t, col); ring(c, cx + s * .33f, cy + s * .07f, s * .05f, t, col);
                    break;
                case IC_LANG:
                    ring(c, cx, cy, s * .4f, t, col); c.drawOval(cx - s * .16f, cy - s * .4f, cx + s * .16f, cy + s * .4f, p); line(c, cx - s * .4f, cy, cx + s * .4f, cy, t, col);
                    break;
                case IC_DRIVER:
                    c.drawRoundRect(cx - s * .28f, cy - s * .28f, cx + s * .28f, cy + s * .28f, dp(4), dp(4), p);
                    for (int i = -1; i <= 1; i++) { line(c, cx + i * s * .16f, cy - s * .28f, cx + i * s * .16f, cy - s * .42f, t, col); line(c, cx + i * s * .16f, cy + s * .28f, cx + i * s * .16f, cy + s * .42f, t, col); line(c, cx - s * .28f, cy + i * s * .16f, cx - s * .42f, cy + i * s * .16f, t, col); line(c, cx + s * .28f, cy + i * s * .16f, cx + s * .42f, cy + i * s * .16f, t, col); }
                    break;
                case IC_REPORT:
                    c.drawRoundRect(cx - s * .4f, cy - s * .28f, cx + s * .4f, cy + s * .28f, dp(4), dp(4), p);
                    line(c, cx - s * .4f, cy - s * .28f, cx, cy + s * .04f, t, col); line(c, cx + s * .4f, cy - s * .28f, cx, cy + s * .04f, t, col);
                    break;
                default: break;
            }
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), k = getResources().getDisplayMetrics().density;
            boolean hot = isPressed() || isFocused();
            float cut = Math.min(w, h) * 0.12f;
            Path shape = new Path();
            shape.moveTo(cut, 1); shape.lineTo(w - 1, 1); shape.lineTo(w - 1, h - cut); shape.lineTo(w - cut, h - 1); shape.lineTo(1, h - 1); shape.lineTo(1, cut); shape.close();
            p.setStyle(Paint.Style.FILL);
            p.setColor(hot ? Color.argb(235, 44, 26, 14) : Color.argb(225, 18, 16, 16));
            c.drawPath(shape, p);
            if (art != 0) dots(c, w, h);
            p.setStyle(Paint.Style.STROKE); p.setStrokeJoin(Paint.Join.ROUND); p.setStrokeWidth(hot ? 3f * k : 1.6f * k);
            p.setColor(hot ? Color.rgb(255, 140, 60) : Color.argb(150, 255, 104, 24));
            c.drawPath(shape, p);
            if (icon != IC_NONE) drawIcon(c, w / 2, h * 0.38f, Math.min(w, h) * 0.46f, hot ? Color.rgb(255, 150, 70) : ORANGE);
            // labels
            p.setStyle(Paint.Style.FILL);
            tp.setTextSize(big ? 30 * k : 14 * k);
            float tw = tp.measureText(title), th = tp.descent() - tp.ascent();
            if (big) {
                p.setColor(Color.argb(215, 0, 0, 0));
                c.drawRoundRect(14 * k, 14 * k, 14 * k + tw + 28 * k, 14 * k + th + 14 * k, 3 * k, 3 * k, p);
                tp.setColor(Color.WHITE);
                c.drawText(title, 28 * k, 14 * k + 7 * k - tp.ascent(), tp);
                if (sub != null) subLabel(c, 14 * k, 14 * k + th + 14 * k + 6 * k, k);
            } else {
                float sh = 0;
                Paint sp = new Paint(Paint.ANTI_ALIAS_FLAG);
                sp.setTextSize(12 * k);
                float subH = sub != null ? sp.descent() - sp.ascent() + 8 * k : 0;
                float ty = h - 14 * k - subH - (subH > 0 ? 6 * k : 0) - th - 8 * k;
                p.setColor(Color.argb(215, 0, 0, 0));
                c.drawRoundRect(12 * k, ty, 12 * k + tw + 18 * k, ty + th + 8 * k, 2 * k, 2 * k, p);
                tp.setColor(Color.WHITE);
                c.drawText(title, 21 * k, ty + 4 * k - tp.ascent(), tp);
                if (sub != null) subLabel(c, 12 * k, h - 14 * k - subH, k);
            }
        }
        void subLabel(Canvas c, float x, float y, float k) {
            Paint sp = new Paint(Paint.ANTI_ALIAS_FLAG);
            sp.setTextSize(12 * k);
            float sw = sp.measureText(sub) + 20 * k, sh = sp.descent() - sp.ascent() + 8 * k;
            p.setStyle(Paint.Style.FILL); p.setColor(Color.argb(215, 0, 0, 0));
            c.drawRoundRect(x, y, x + sw, y + sh, 3 * k, 3 * k, p);
            sp.setColor(Color.rgb(215, 220, 228));
            c.drawText(sub, x + 10 * k, y + 4 * k - sp.ascent(), sp);
        }
    }

    TextView text(String s, float sp, int color, boolean bold) {
        TextView tv = new TextView(this);
        tv.setText(s);
        tv.setTextSize(sp);
        tv.setTextColor(color);
        if (bold) tv.setTypeface(Typeface.DEFAULT_BOLD);
        return tv;
    }

    LinearLayout card() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setBackground(new PanelDrawable(dp(4), dp(1), PANEL, LINE, true, false));
        c.setPadding(dp(16), dp(16), dp(16), dp(14));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.bottomMargin = dp(10);
        c.setLayoutParams(lp);
        return c;
    }

    // a focusable view whose background shows the orange focus ring
    void ringOnFocus(View v, SolidDrawable d) {
        v.setFocusable(true);
        v.setDefaultFocusHighlightEnabled(false);
        v.setOnFocusChangeListener((x, f) -> { d.focused = f; x.invalidate(); });
    }

    TextView button(String s, boolean accent, Runnable r) {
        TextView tv = text(s, 15, Color.WHITE, true);
        tv.setGravity(Gravity.CENTER);
        SolidDrawable d = new SolidDrawable(dp(6), accent ? ORANGE : Color.rgb(34, 38, 45), accent ? 0 : LINE, dp(2));
        tv.setBackground(d);
        ringOnFocus(tv, d);
        tv.setPadding(dp(16), dp(13), dp(16), dp(13));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = dp(8);
        tv.setLayoutParams(lp);
        tv.setOnClickListener(v -> r.run());
        return tv;
    }

    // a pill with a solid color (header chips): its click
    TextView pill(String s, int color, int textColor, Runnable r) {
        TextView tv = text(s, 13, textColor, true);
        SolidDrawable d = new SolidDrawable(-1, color, 0, dp(2));
        tv.setBackground(d);
        tv.setPadding(dp(14), dp(7), dp(14), dp(7));
        tv.setGravity(Gravity.CENTER);
        if (r != null) { ringOnFocus(tv, d); tv.setOnClickListener(v -> r.run()); }
        return tv;
    }

    // a row of options (wrapping), one selected
    View chips(String[] labels, int sel, java.util.function.IntConsumer pick) {
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        LinearLayout row = null;
        int used = 0, maxW = getResources().getDisplayMetrics().widthPixels - dp(100);
        for (int i = 0; i < labels.length; i++) {
            final int k = i;
            TextView tv = text(labels[i], 14, Color.WHITE, true);
            SolidDrawable d = new SolidDrawable(-1, i == sel ? ORANGE : Color.rgb(32, 36, 42), i == sel ? 0 : LINE, dp(2));
            tv.setBackground(d);
            ringOnFocus(tv, d);
            tv.setPadding(dp(14), dp(8), dp(14), dp(8));
            tv.measure(0, 0);
            int w = tv.getMeasuredWidth() + dp(8);
            if (row == null || used + w > maxW) {
                row = new LinearLayout(this);
                col.addView(row);
                used = 0;
            }
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, -2);
            lp.rightMargin = dp(8);
            lp.topMargin = dp(6);
            row.addView(tv, lp);
            used += w;
            tv.setOnClickListener(v -> pick.accept(k));
        }
        return col;
    }

    void line(LinearLayout c, String title, String value) {
        LinearLayout r = new LinearLayout(this);
        r.setPadding(0, dp(4), 0, dp(4));
        TextView a = text(title, 14, SUB, false), b = text(value, 14, TEXT, false);
        r.addView(a, new LinearLayout.LayoutParams(0, -2, 1f));
        b.setGravity(Gravity.END);
        r.addView(b, new LinearLayout.LayoutParams(0, -2, 1.3f));
        c.addView(r);
    }

    View spacer(int h) { View v = new View(this); v.setLayoutParams(new LinearLayout.LayoutParams(-1, dp(h))); return v; }

    // two cards side by side on a wide screen, stacked on a narrow one
    void pair(View a, View b) {
        if (!wide()) { body.addView(a); body.addView(b); return; }
        LinearLayout row = new LinearLayout(this);
        row.setBaselineAligned(false);
        LinearLayout.LayoutParams la = new LinearLayout.LayoutParams(0, -2, 1f), lb = new LinearLayout.LayoutParams(0, -2, 1f);
        la.rightMargin = dp(5); lb.leftMargin = dp(5);
        ((LinearLayout.LayoutParams) a.getLayoutParams()).bottomMargin = 0;
        ((LinearLayout.LayoutParams) b.getLayoutParams()).bottomMargin = 0;
        row.addView(a, la);
        row.addView(b, lb);
        LinearLayout.LayoutParams lr = new LinearLayout.LayoutParams(-1, -2);
        lr.bottomMargin = dp(10);
        body.addView(row, lr);
    }

    // ---- data folder files
    File data(String n) { return new File(Installer.dataDir(this), n); }

    String readFile(String n) {
        try { return new String(Files.readAllBytes(data(n).toPath()), StandardCharsets.UTF_8); } catch (Exception e) { return ""; }
    }

    static float parseF(String x) { try { return Float.parseFloat(x); } catch (Exception e) { return 1f; } }
    String ini(String key, String def) {
        for (String l : readFile("bo3recomp.ini").split("\n")) if (l.startsWith(key + "=")) return l.substring(key.length() + 1).trim();
        return def;
    }

    // bo3recomp.ini keeps the game's own comments and sections; only this key's line changes
    void setIni(String key, String section, String value) {
        List<String> out = new ArrayList<>();
        boolean done = false, inSec = false, hadSec = false;
        for (String l : readFile("bo3recomp.ini").split("\n", -1)) {
            String tl = l.trim();
            if (tl.startsWith("[")) {
                if (inSec && !done) { out.add(key + "=" + value); done = true; }
                inSec = tl.equals("[" + section + "]");
                hadSec |= inSec;
            }
            if (!done && l.startsWith(key + "=")) { out.add(key + "=" + value); done = true; continue; }
            if (!(l.isEmpty() && out.isEmpty())) out.add(l);
        }
        if (!done) {
            if (!hadSec) out.add("[" + section + "]");
            out.add(key + "=" + value);
        }
        try { Files.write(data("bo3recomp.ini").toPath(), (String.join("\n", out) + "\n").getBytes(StandardCharsets.UTF_8)); }
        catch (Exception e) { Toast.makeText(this, e.getMessage(), Toast.LENGTH_LONG).show(); }
    }

    // pad_extra.txt: the touch controls' size / vibration / auto-hide (VirtualPad.loadExtra)
    String padExtra(String key, String def) {
        for (String l : readFile("pad_extra.txt").split("\n")) if (l.startsWith(key + "=")) return l.substring(key.length() + 1).trim();
        return def;
    }

    void setPadExtra(String key, String value) {
        StringBuilder sb = new StringBuilder();
        boolean done = false;
        for (String l : readFile("pad_extra.txt").split("\n")) {
            if (l.trim().isEmpty()) continue;
            if (l.startsWith(key + "=")) { sb.append(key).append('=').append(value).append('\n'); done = true; }
            else sb.append(l).append('\n');
        }
        if (!done) sb.append(key).append('=').append(value).append('\n');
        try { Files.write(data("pad_extra.txt").toPath(), sb.toString().getBytes(StandardCharsets.UTF_8)); } catch (Exception ignored) { }
    }

    String account() {   // "" = signed out, null = skipped (no account)
        String name = "", skip = "";
        for (String l : readFile("account.txt").split("\n")) {
            if (l.startsWith("username=")) name = l.substring(9).trim();
            if (l.equals("skip=1")) skip = "1";
        }
        return !skip.isEmpty() ? null : name;
    }

    String accountLabel() { String a = account(); return a == null ? t("No account") : a.isEmpty() ? t("Not signed in") : a; }

    boolean installed() { return Installer.isInstalled(this); }

    String link(String key, String def) { String u = ini(key, ""); return u.isEmpty() ? def : u; }

    void open(String url) {
        try { startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url))); } catch (Exception e) { Toast.makeText(this, url, Toast.LENGTH_LONG).show(); }
    }

    // ---- life cycle
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        try { Installer.load(); } catch (Throwable th) { android.util.Log.w("BO3", "launcher: " + th); }   // (LogUpload.defaultConfig)
        lang = langOf(this);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        FrameLayout root = new FrameLayout(this);
        root.setFocusable(true);                  // (the first widget must not start with the focus ring: it shows only when a pad / keys move it)
        root.setFocusableInTouchMode(true);
        HomeScreen.BackgroundView sub = new HomeScreen.BackgroundView(this);
        sub.dim = true;
        dotsView = sub;
        root.addView(dotsView, new FrameLayout.LayoutParams(-1, -1));
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(0, dp(24), 0, 0);
        root.addView(col, new FrameLayout.LayoutParams(-1, -1));
        setContentView(root);
        root.requestFocus();
        content = col;
        // the game's account prompt is not needed when the player comes from here (account.cpp)
        try { data("from_launcher").createNewFile(); } catch (Exception ignored) { }
        build();
    }

    LinearLayout content;

    // (re)builds the header, the section strip and the section
    void build() {
        content.removeAllViews();
        if (home) {
            content.setPadding(0, 0, 0, 0);
            dotsView.setVisibility(View.GONE);
            tabBar = null; scroll = null; body = null; serverChip = null; whoChip = null;
            homeScreen = new HomeScreen(this);
            content.addView(homeScreen.build(), new LinearLayout.LayoutParams(-1, 0, 1f));
            return;
        }
        content.setPadding(0, dp(24), 0, 0);
        dotsView.setVisibility(View.VISIBLE);
        homeScreen = null;
        int side = dp(14);
        // header: Discord left, the status chips and YouTube right
        LinearLayout head = new LinearLayout(this);
        head.setGravity(Gravity.CENTER_VERTICAL);
        head.setPadding(side, dp(4), side, dp(8));
        TextView backPill = pill("‹ " + t("HOME"), Color.rgb(34, 39, 49), TEXT, () -> goHome());
        LinearLayout.LayoutParams bpl = new LinearLayout.LayoutParams(-2, -2);
        bpl.rightMargin = dp(6);
        head.addView(backPill, bpl);
        head.addView(pill("DISCORD", Color.rgb(88, 101, 242), Color.WHITE, () -> open(link("discord_url", DISCORD_URL))));
        View fill = new View(this);
        head.addView(fill, new LinearLayout.LayoutParams(0, 1, 1f));
        whoChip = pill(accountLabel(), Color.rgb(34, 39, 49), TEXT, null);
        serverChip = pill("• " + serverText, Color.rgb(34, 39, 49), serverColor, null);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, -2);
        lp.rightMargin = dp(6);
        if (wide()) { head.addView(whoChip, lp); LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(-2, -2); l2.rightMargin = dp(6); head.addView(serverChip, l2); }
        head.addView(pill("YOUTUBE", Color.rgb(230, 33, 33), Color.WHITE, () -> open(link("youtube_url", YOUTUBE_URL))));
        content.addView(head);
        // the section strip
        HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        tabBar = new LinearLayout(this);
        tabBar.setGravity(Gravity.CENTER_VERTICAL);
        tabBar.setBackground(new PanelDrawable(dp(4), dp(1), Color.argb(232, 6, 8, 12), LINE, false, false));
        hs.addView(tabBar);
        LinearLayout.LayoutParams hp = new LinearLayout.LayoutParams(-1, -2);
        hp.leftMargin = side; hp.rightMargin = side; hp.bottomMargin = dp(10);
        content.addView(hs, hp);
        scroll = new ScrollView(this);
        body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(side, dp(2), side, dp(24));
        LinearLayout colw = new LinearLayout(this);   // (a centred column on wide screens)
        colw.setGravity(Gravity.CENTER_HORIZONTAL);
        colw.addView(body, new LinearLayout.LayoutParams(Math.min(getResources().getDisplayMetrics().widthPixels, dp(1060)), -2));
        scroll.addView(colw);
        content.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1f));
        show(tab);
    }

    @Override
    protected void onResume() {
        super.onResume();
        running = true;
        if (!home) show(tab);
        pollServer();
    }

    @Override
    protected void onPause() {
        super.onPause();
        running = false;
    }

    void switchTab(int d) { settingsPage = -1; int t = (tab - 1 + 4 + d) % 4 + 1; show(t); }   // (1..4: the home screen is the play screen)

    void show(int tb) {
        tab = tb == 0 ? 1 : tb;
        tb = tab;
        tabBar.removeAllViews();
        for (int i = 1; i < TAB_KEYS.length; i++) {
            final int k = i;
            TextView v = text(t(TAB_KEYS[i]), 14, i == tab ? Color.WHITE : Color.rgb(190, 196, 206), true);
            SolidDrawable d = new SolidDrawable(dp(3), i == tab ? ORANGE : 0, 0, dp(2));
            v.setBackground(d);
            ringOnFocus(v, d);
            v.setPadding(dp(18), dp(11), dp(18), dp(11));
            v.setOnClickListener(x -> { settingsPage = -1; show(k); });
            tabBar.addView(v);
        }
        body.removeAllViews();
        if (scroll != null) scroll.scrollTo(0, 0);
        switch (tab) {
            case 0: playTab(); break;
            case 1: accountTab(); break;
            case 2: onlineTab(); break;
            case 3: settingsTab(); break;
            default: installTab(); break;
        }
        if (whoChip != null) whoChip.setText(accountLabel());
    }

    // game pad: L1 / R1 sections, L2 Discord, R2 YouTube, B back; the focus moves with the D-pad / stick and A clicks (the views)
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) {
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_BUTTON_L1: if (!home) switchTab(-1); return true;
                case KeyEvent.KEYCODE_BUTTON_R1: if (!home) switchTab(1); return true;
                case KeyEvent.KEYCODE_BUTTON_L2: open(link("discord_url", DISCORD_URL)); return true;
                case KeyEvent.KEYCODE_BUTTON_R2: open(link("youtube_url", YOUTUBE_URL)); return true;
                case KeyEvent.KEYCODE_BUTTON_B:
                    if (home) return true;
                    if (tab == 3 && settingsPage >= 0) { settingsPage = -1; show(3); } else goHome();
                    return true;
                default: break;
            }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public void onBackPressed() {
        if (!home) {
            if (tab == 3 && settingsPage >= 0) { settingsPage = -1; show(3); } else goHome();
            return;
        }
        super.onBackPressed();
    }

    // ---- Play
    void launch(String mode) {
        if (!installed()) { go(4); Toast.makeText(this, t("First the game has to be installed."), Toast.LENGTH_LONG).show(); return; }
        getSharedPreferences("launcher", 0).edit().putString("sel_mode", mode).apply();
        startActivity(new Intent(this, GameStart.activityFor(mode)));
    }

    // the mode the PLAY button starts: the one chosen on the home screen (Multiplayer until another is chosen)
    String selMode() { return "zm".equals(getSharedPreferences("launcher", 0).getString("sel_mode", "mp")) ? "zm" : "mp"; }

    void chooseMode(String m) {
        getSharedPreferences("launcher", 0).edit().putString("sel_mode", m).apply();
        if (home) build();
    }

    // to one of the tab screens (0 play .. 4 install) from the home screen
    void go(int tb) { tab = tb; settingsPage = -1; home = false; build(); }

    void goHome() { home = true; settingsPage = -1; build(); }

    void playTab() {
        if (!installed()) {
            LinearLayout c = card();
            c.addView(text(t("The game is not installed yet"), 17, TEXT, true));
            TextView s = text(t("Done once: pick the files of your own copy of Black Ops III and they are converted."), 14, SUB, false);
            s.setPadding(0, dp(6), 0, 0);
            c.addView(s);
            c.addView(button(t("Install now"), true, () -> show(4)));
            body.addView(c);
        }
        int th = dp(wide() ? 230 : 190);
        TileView z = new TileView("ZOMBIES", t("Co-op, 1 to 4 players"), Color.rgb(235, 40, 40), IC_NONE, true, () -> launch("zm"));
        TileView m = new TileView(t("MULTIPLAYER"), t("Public matches, custom games, freerun"), Color.rgb(255, 205, 40), IC_NONE, true, () -> launch("mp"));
        z.setLayoutParams(new LinearLayout.LayoutParams(-1, th));
        m.setLayoutParams(new LinearLayout.LayoutParams(-1, th));
        if (wide()) {
            LinearLayout row = new LinearLayout(this);
            LinearLayout.LayoutParams la = new LinearLayout.LayoutParams(0, th, 1f), lb = new LinearLayout.LayoutParams(0, th, 1f);
            la.rightMargin = dp(5); lb.leftMargin = dp(5);
            row.addView(z, la);
            row.addView(m, lb);
            LinearLayout.LayoutParams lr = new LinearLayout.LayoutParams(-1, th);
            lr.bottomMargin = dp(10);
            body.addView(row, lr);
        } else {
            ((LinearLayout.LayoutParams) z.getLayoutParams()).bottomMargin = dp(10);
            ((LinearLayout.LayoutParams) m.getLayoutParams()).bottomMargin = dp(10);
            body.addView(z);
            body.addView(m);
        }
        LinearLayout i = card();
        line(i, t("Account"), accountLabel());
        line(i, t("Video driver"), driverName());
        String st = GpuSettings.state(this);
        int lad = GpuSettings.ladder(this);
        if (lad > 0) line(i, t("Automatic recovery"), String.format(t("level %d of %d"), lad, GpuSettings.LADDER_MAX));
        if (st.startsWith("starting")) line(i, t("Last start"), t("did not show a picture"));
        body.addView(i);
    }

    String driverName() {
        switch (GpuSettings.choice(this)) {
            case GpuSettings.TURNIP: return "Turnip";
            case GpuSettings.STOCK: return t("Phone's");
            case GpuSettings.CUSTOM: return String.valueOf(GpuSettings.customName(this));
            default: return t("Automatic");
        }
    }

    // ---- Account
    void accountTab() {
        String acc = account();
        LinearLayout c = card();
        c.addView(text(accountLabel(), 20, TEXT, true));
        TextView s = text(acc != null && !acc.isEmpty() ? t("Your name in the game. Your progress is saved in the cloud.")
            : t("With an account you play online and your progress is saved in the cloud. The username is your name in the game."), 14, SUB, false);
        s.setPadding(0, dp(6), 0, 0);
        c.addView(s);
        if (acc == null || acc.isEmpty()) {
            c.addView(button(t("Sign in"), true, this::signInDialog));
            c.addView(button(t("Create account"), false, this::registerDialog));
            if (acc != null) c.addView(button(t("Play without an account"), false, () -> { setAccountFile("skip=1\n"); show(1); }));
            c.addView(button(t("Forgot my password"), false, () -> new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle(t("Forgot my password"))
                .setMessage(t("It is done from the game: when you open it, on the account screen, choose \"Forgot my password\"."))
                .setPositiveButton("OK", null).show()));
        } else {
            c.addView(button(t("Switch account / sign out"), false, () -> new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle(t("Sign out"))
                .setMessage(acc)
                .setPositiveButton(t("Sign out"), (d, w) -> { data("account.txt").delete(); show(1); })
                .setNegativeButton(t("Cancel"), null).show()));
        }
        Map<String, Long> st = Stats.read(this);
        LinearLayout s2 = card();
        s2.addView(text(t("Statistics of this phone"), 17, TEXT, true));
        s2.addView(spacer(6));
        line(s2, t("Time in Zombies"), hours(st.get("zm_ms")));
        line(s2, t("Time in Multiplayer"), hours(st.get("mp_ms")));
        line(s2, t("Times you opened Zombies"), String.valueOf(st.containsKey("zm_runs") ? st.get("zm_runs") : 0));
        line(s2, t("Times you opened Multiplayer"), String.valueOf(st.containsKey("mp_runs") ? st.get("mp_runs") : 0));
        pair(c, s2);
    }

    static String hours(Long ms) {
        long m = (ms == null ? 0 : ms) / 60000;
        return m < 60 ? m + " min" : (m / 60) + " h " + (m % 60) + " min";
    }

    void setAccountFile(String content) {
        try { Files.write(data("account.txt").toPath(), content.getBytes(StandardCharsets.UTF_8)); } catch (Exception ignored) { }
    }

    String url() { return LogUpload.config(this, "supabase_url"); }
    String key() { return LogUpload.config(this, "supabase_key"); }

    String[] apiHeaders(boolean json) {
        return json ? new String[] { "apikey", key(), "Content-Type", "application/json" } : new String[] { "apikey", key() };
    }

    // one POST/GET to the backend off the UI thread: cb(status, body)
    void api(String method, String path, String[] headers, String body, java.util.function.BiConsumer<Integer, String> cb) {
        new Thread(() -> {
            byte[] r = Http.request(method, url() + path, headers, body == null ? null : body.getBytes(StandardCharsets.UTF_8), 15000);
            int status = ((r[0] & 255) << 24) | ((r[1] & 255) << 16) | ((r[2] & 255) << 8) | (r[3] & 255);
            String s = new String(r, 4, r.length - 4, StandardCharsets.UTF_8);
            ui.post(() -> cb.accept(status, s));
        }).start();
    }

    String err(int status, String body) {
        if (status == 0) return t("No connection.");
        try {
            JSONObject o = new JSONObject(body);
            for (String k : new String[] { "msg", "error_description", "message", "error" }) if (o.has(k)) return o.getString(k);
        } catch (Exception ignored) { }
        return "Error " + status;
    }

    LinearLayout form(String msg, EditText... fields) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(dp(20), dp(8), dp(20), 0);
        if (msg != null) l.addView(text(msg, 14, SUB, false));
        for (EditText e : fields) l.addView(e);
        return l;
    }

    EditText field(String hint, boolean secret) {
        EditText e = new EditText(this);
        e.setHint(hint);
        e.setSingleLine(true);
        e.setInputType(secret ? InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD : InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        return e;
    }

    void signInDialog() {
        if (url().isEmpty()) { Toast.makeText(this, t("This version has no online server."), Toast.LENGTH_LONG).show(); return; }
        EditText u = field(t("Username"), false), p = field(t("Password"), true);
        AlertDialog d = new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert).setTitle(t("Sign in"))
            .setView(form(null, u, p)).setPositiveButton(t("Enter"), null).setNegativeButton(t("Cancel"), null).create();
        d.show();
        d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String name = u.getText().toString().trim(), pass = p.getText().toString();
            if (name.isEmpty() || pass.isEmpty()) return;
            d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(false);
            api("POST", "/rest/v1/rpc/resolve_login", apiHeaders(true), new JSONObject(java.util.Map.of("p_username", name, "p_password", pass)).toString(), (st, body) -> {
                String email = body.replace("\"", "").trim();
                if (st != 200 || email.isEmpty() || email.equals("null")) {
                    d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(true);
                    Toast.makeText(this, st == 200 ? t("Wrong username or password.") : err(st, body), Toast.LENGTH_LONG).show();
                    return;
                }
                api("POST", "/auth/v1/token?grant_type=password", apiHeaders(true), new JSONObject(java.util.Map.of("email", email, "password", pass)).toString(), (st2, b2) -> {
                    saveSession(d, name, st2, b2);
                });
            });
        });
    }

    void registerDialog() {
        if (url().isEmpty()) { Toast.makeText(this, t("This version has no online server."), Toast.LENGTH_LONG).show(); return; }
        EditText u = field(t("Username") + " (3-15: a-z, 0-9, _)", false), p = field(t("Password") + " (6+)", true),
            p2 = field(t("Repeat password"), true), e = field(t("Email (to recover the password)"), false);
        AlertDialog d = new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert).setTitle(t("Create account"))
            .setView(form(null, u, p, p2, e))
            .setPositiveButton(t("Create"), null).setNegativeButton(t("Cancel"), null).create();
        d.show();
        d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String name = u.getText().toString().trim(), pass = p.getText().toString(), mail = e.getText().toString().trim();
            String bad = !name.matches("[A-Za-z0-9_]{3,15}") ? t("Invalid name: 3 to 15 characters, only letters, numbers and _.")
                : pass.length() < 6 ? t("The password needs at least 6 characters.")
                : !pass.equals(p2.getText().toString()) ? t("The passwords do not match.")
                : !mail.contains("@") || !mail.contains(".") ? t("Invalid email.") : null;
            if (bad != null) { Toast.makeText(this, bad, Toast.LENGTH_LONG).show(); return; }
            d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(false);
            api("POST", "/rest/v1/rpc/username_available", apiHeaders(true), new JSONObject(java.util.Map.of("p_username", name)).toString(), (st, body) -> {
                if (st != 200 || !body.contains("true")) {
                    d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(true);
                    Toast.makeText(this, st == 200 ? "\"" + name + "\" is taken." : err(st, body), Toast.LENGTH_LONG).show();
                    return;
                }
                try {
                    JSONObject su = new JSONObject().put("email", mail).put("password", pass).put("data", new JSONObject().put("username", name));
                    api("POST", "/auth/v1/signup", apiHeaders(true), su.toString(), (st2, b2) -> {
                        String token = tokenOf(b2);
                        if (st2 != 200 || token.isEmpty()) {
                            d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(true);
                            Toast.makeText(this, st2 == 200 ? "Email confirmation needed." : err(st2, b2), Toast.LENGTH_LONG).show();
                            return;
                        }
                        String[] h = { "apikey", key(), "Authorization", "Bearer " + token, "Content-Type", "application/json" };
                        api("POST", "/rest/v1/profiles", h, "{\"username\":\"" + name + "\"}", (st3, b3) -> {
                            if (st3 < 200 || st3 >= 300) {
                                d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(true);
                                Toast.makeText(this, st3 == 409 ? "\"" + name + "\" is taken." : err(st3, b3), Toast.LENGTH_LONG).show();
                                return;
                            }
                            saveSession(d, name, 200, b2);
                        });
                    });
                } catch (Exception ex) { d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(true); }
            });
        });
    }

    static String tokenOf(String body) {
        try { return new JSONObject(body).optString("access_token", ""); } catch (Exception e) { return ""; }
    }

    // the same file the game reads (account.cpp: username= / refresh=)
    void saveSession(AlertDialog d, String name, int status, String body) {
        String refresh = "";
        try { refresh = new JSONObject(body).optString("refresh_token", ""); } catch (Exception ignored) { }
        if (status != 200 || refresh.isEmpty()) {
            d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(true);
            Toast.makeText(this, t("Could not sign in, try again."), Toast.LENGTH_LONG).show();
            return;
        }
        setAccountFile("# BO3 Recomp online account (delete this file to sign out / be asked again)\nusername=" + name + "\nrefresh=" + refresh + "\n");
        d.dismiss();
        Toast.makeText(this, t("Signed in") + ": " + name, Toast.LENGTH_SHORT).show();
        show(1);
    }

    // ---- Online
    void boardCard(LinearLayout parent, String title, String valueName, List<String[]> rows) {
        LinearLayout c = card();
        c.addView(text(title, 17, TEXT, true));
        TextView s = text(t("Last 30 days · online games only"), 12, SUB, false);
        s.setPadding(0, dp(2), 0, dp(8));
        c.addView(s);
        if (rows.isEmpty()) {
            c.addView(text(boardState == 0 ? t("Loading...") : boardState == 2 ? t("The ranking is not available on this server yet.") : t("No results yet. Play online to appear here."), 14, Color.rgb(205, 210, 218), false));
        } else {
            int rank = 1;
            for (String[] r : rows) {
                int col = rank == 1 ? Color.rgb(255, 190, 90) : rank <= 3 ? Color.rgb(235, 238, 243) : Color.rgb(190, 196, 205);
                LinearLayout row = new LinearLayout(this);
                row.setPadding(0, dp(3), 0, dp(3));
                row.addView(text(String.valueOf(rank), 14, col, false), new LinearLayout.LayoutParams(dp(26), -2));
                row.addView(text(r[0], 14, col, false), new LinearLayout.LayoutParams(0, -2, 1f));
                row.addView(text(r[1] + " " + valueName, 14, col, false));
                c.addView(row);
                if (++rank > 10) break;
            }
        }
        parent.addView(c);
    }

    void onlineTab() {
        LinearLayout c = card();
        c.addView(text(accountLabel(), 20, TEXT, true));
        c.addView(spacer(6));
        line(c, t("Server"), serverText);
        line(c, t("Players online"), players < 0 ? "-" : String.valueOf(players));
        line(c, t("Open games"), games < 0 ? "-" : String.valueOf(games));
        String acc = account();
        if (acc == null || acc.isEmpty()) c.addView(button(t("Account"), true, () -> show(1)));
        body.addView(c);
        LinearLayout a = new LinearLayout(this), b = new LinearLayout(this);
        a.setOrientation(LinearLayout.VERTICAL); b.setOrientation(LinearLayout.VERTICAL);
        boardCard(a, t("Most kills · Multiplayer"), t("kills"), boardMp);
        boardCard(b, t("Highest round · Zombies"), t("round"), boardZm);
        for (View v : new View[] { a, b }) v.setLayoutParams(new LinearLayout.LayoutParams(-1, -2));
        pair(a, b);
        body.addView(button(t("Refresh"), false, this::pollServer));
        LinearLayout h = card();
        h.addView(text(t("How to play online"), 17, TEXT, true));
        TextView tv = text(t("1. Sign in in the Account section.\n2. Open Zombies or Multiplayer.\n3. In the game menu pick \"Play online\" or \"Find a match\". Another player who is signed in shows up by itself."), 14, SUB, false);
        tv.setPadding(0, dp(6), 0, 0);
        h.addView(tv);
        LinearLayout.LayoutParams lp = (LinearLayout.LayoutParams) h.getLayoutParams();
        lp.topMargin = dp(10);
        body.addView(h);
    }

    final Runnable poller = () -> { if (running) pollServer(); };

    void pollServer() {
        if (url().isEmpty()) {
            serverText = t("No server (build without online)");
            serverColor = SUB;
            refreshChip();
            return;
        }
        final long t0 = System.currentTimeMillis();
        api("GET", "/auth/v1/health", apiHeaders(false), null, (st, body) -> {
            long ms = System.currentTimeMillis() - t0;
            latencyMs = st == 200 ? (int) ms : -1;
            if (st == 200) { serverText = t("Online (") + ms + " ms)"; serverColor = OK; }
            else { serverText = st == 0 ? t("No connection") : t("Unavailable (") + st + ")"; serverColor = ERR; players = games = -1; }
            refreshChip();
            if (st != 200) return;
            api("POST", "/rest/v1/rpc/launcher_stats", apiHeaders(true), "{}", (s2, b2) -> {
                try {
                    JSONObject o = new JSONObject(b2);
                    players = o.getInt("players");
                    games = o.getInt("games");
                } catch (Exception e) { players = games = -1; }
                if (!home && tab == 2) show(2);
            });
            for (int m = 0; m < 2; m++) {
                final boolean mp = m == 0;
                api("POST", "/rest/v1/rpc/leaderboard_top", apiHeaders(true), mp ? "{\"p_mode\":\"mp\"}" : "{\"p_mode\":\"zm\"}", (s3, b3) -> {
                    List<String[]> rows = new ArrayList<>();
                    if (s3 == 200) {
                        boardState = 1;
                        try {
                            JSONArray arr = new JSONArray(b3);
                            for (int i = 0; i < arr.length(); i++) rows.add(new String[] { arr.getJSONObject(i).getString("username"), String.valueOf(arr.getJSONObject(i).getLong("value")) });
                        } catch (Exception ignored) { }
                    } else boardState = 2;
                    if (mp) boardMp = rows; else boardZm = rows;
                    if (!home && tab == 2) show(2);
                });
            }
        });
        ui.removeCallbacks(poller);
        ui.postDelayed(poller, 20000);
    }

    void refreshChip() {
        if (serverChip != null) { serverChip.setText("• " + serverText); serverChip.setTextColor(serverColor); }
        if (homeScreen != null) homeScreen.refresh();
        if (!home && tab == 2) show(2);
    }

    // ---- Settings: a tile grid, one page per tile
    void settingsTab() {
        if (settingsPage < 0) {
            int th = dp(wide() ? 170 : 140);
            Object[][] tiles = {
                { "VIDEO", "Resolution, FPS limit", IC_VIDEO }, { "PERFORMANCE", "Shadows, light shaders, FPS counter", IC_PERF },
                { "CONTROLS", "Controller buttons", IC_PAD }, { "LANGUAGE", "Language of this launcher (not of the game)", IC_LANG },
                { "DRIVER", "Video driver", IC_DRIVER }, { "REPORTS", "Error reports", IC_REPORT } };
            int cols = wide() ? 2 : 1;
            LinearLayout row = null;
            for (int i = 0; i < tiles.length; i++) {
                final int k = i;
                String name = i == 4 ? t("Video driver").toUpperCase() : i == 5 ? t("Error reports").toUpperCase() : t((String) tiles[i][0]);
                String sub = i == 4 ? driverName() : i == 5 ? "" : t((String) tiles[i][1]);
                if (i == 3) sub = t("Language of this launcher (not of the game)");
                TileView tv = new TileView(name, sub.isEmpty() ? null : sub, 0, (Integer) tiles[i][2], false, () -> { settingsPage = k; show(3); });
                if (i % cols == 0) {
                    row = new LinearLayout(this);
                    LinearLayout.LayoutParams lr = new LinearLayout.LayoutParams(-1, th);
                    lr.bottomMargin = dp(10);
                    body.addView(row, lr);
                }
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(cols == 1 ? -1 : 0, th, cols == 1 ? 0f : 1f);
                if (cols == 2) { if (i % 2 == 0) lp.rightMargin = dp(5); else lp.leftMargin = dp(5); }
                row.addView(tv, lp);
            }
            TextView n = text(t("Changes apply the next time you open the game."), 13, SUB, false);
            body.addView(n);
            return;
        }
        String[] titles = { "VIDEO", "PERFORMANCE", "CONTROLS", "LANGUAGE", "Video driver", "Error reports" };
        LinearLayout top = new LinearLayout(this);
        top.setGravity(Gravity.CENTER_VERTICAL);
        TextView back = button(t("< Back"), false, () -> { settingsPage = -1; show(3); });
        ((LinearLayout.LayoutParams) back.getLayoutParams()).topMargin = 0;
        top.addView(back, new LinearLayout.LayoutParams(-2, -2));
        TextView ttl = text(settingsPage >= 4 ? t(titles[settingsPage]).toUpperCase() : t(titles[settingsPage]), 22, Color.WHITE, true);
        ttl.setPadding(dp(14), 0, 0, 0);
        top.addView(ttl);
        LinearLayout.LayoutParams lt = new LinearLayout.LayoutParams(-1, -2);
        lt.bottomMargin = dp(10);
        body.addView(top, lt);
        LinearLayout v = card();
        switch (settingsPage) {
            case 0: {
                v.addView(text(t("Internal resolution"), 14, SUB, false));
                float[] sc = OptionsPanel.SCALES;
                String[] sl = new String[sc.length];
                float cur = 0.5f;
                try { cur = Float.parseFloat(ini("render_scale", "0.5")); } catch (Exception ignored) { }
                int si = 0;
                for (int i = 0; i < sc.length; i++) { sl[i] = Math.round(sc[i] * 100) + "%"; if (Math.abs(sc[i] - cur) < 0.01f) si = i; }
                v.addView(chips(sl, si, i -> { setIni("render_scale", "video", String.valueOf(sc[i])); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("FPS limit"), 14, SUB, false));
                int[] lim = { 20, 25, 30, 60, 120 };
                String[] ll = new String[lim.length];
                int curL = 30, li = 2;
                try { curL = Integer.parseInt(ini("fps_limit", "30")); } catch (Exception ignored) { }
                for (int i = 0; i < lim.length; i++) { ll[i] = String.valueOf(lim[i]); if (lim[i] == curL) li = i; }
                v.addView(chips(ll, li, i -> { setIni("fps_limit", "video", String.valueOf(lim[i])); show(3); }));
                break;
            }
            case 1: {
                v.addView(text(t("Shadows"), 14, SUB, false));
                int sh = 1;
                try { sh = Math.max(0, Math.min(2, Integer.parseInt(ini("shadows", "1")))); } catch (Exception ignored) { }
                v.addView(chips(new String[] { t("Low (faster)"), t("High"), t("Off (fastest)") }, sh, i -> { setIni("shadows", "video", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Light shaders (weak GPUs)"), 14, SUB, false));
                v.addView(chips(new String[] { t("Off"), t("On") }, ini("lite_shaders", "0").equals("1") ? 1 : 0, i -> { setIni("lite_shaders", "video", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Distant models"), 14, SUB, false));
                v.addView(chips(new String[] { t("Normal"), t("Simplified") }, parseF(ini("lod_scale", "1")) > 1f ? 1 : 0, i -> { setIni("lod_scale", "video", i == 1 ? "4" : "1"); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Dynamic resolution"), 14, SUB, false));
                v.addView(chips(new String[] { t("Off"), t("Hold ~30 FPS") }, ini("dynamic_res", "0").equals("1") ? 1 : 0, i -> { setIni("dynamic_res", "video", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Intro video"), 14, SUB, false));
                v.addView(chips(new String[] { t("Play"), t("Skip") }, ini("skip_intro", "0").equals("1") ? 1 : 0, i -> { setIni("skip_intro", "video", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Share shaders"), 14, SUB, false));
                v.addView(chips(new String[] { t("Share and receive"), t("Receive only") }, ini("share_shader_lists", "0").equals("1") ? 0 : 1, i -> { setIni("share_shader_lists", "video", i == 0 ? "1" : "0"); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Shader loading"), 14, SUB, false));
                v.addView(chips(new String[] { t("Dynamic (as you play)"), t("Preload (before the match)") }, ini("shader_preload", "0").equals("1") ? 1 : 0, i -> { setIni("shader_preload", "video", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Lower the FPS when idle (no input for)"), 14, SUB, false));
                int[] idleMin = { 0, 1, 2, 5, 10, 15 };
                String[] iml = new String[idleMin.length];
                int curIm = 5, imi = 3;
                try { curIm = Integer.parseInt(ini("idle_minutes", "5")); } catch (Exception ignored) { }
                for (int i = 0; i < idleMin.length; i++) { iml[i] = i == 0 ? t("Off") : idleMin[i] + " min"; if (idleMin[i] == curIm) imi = i; }
                v.addView(chips(iml, imi, i -> { setIni("idle_minutes", "video", String.valueOf(idleMin[i])); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("FPS when idle"), 14, SUB, false));
                int[] idleFps = { 15, 30, 60 };
                int curIf = 30, ifi = 1;
                try { curIf = Integer.parseInt(ini("idle_fps", "30")); } catch (Exception ignored) { }
                String[] ifl = new String[idleFps.length];
                for (int i = 0; i < idleFps.length; i++) { ifl[i] = String.valueOf(idleFps[i]); if (idleFps[i] == curIf) ifi = i; }
                v.addView(chips(ifl, ifi, i -> { setIni("idle_fps", "video", String.valueOf(idleFps[i])); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("FPS counter"), 14, SUB, false));
                int ov = 0;
                try { ov = Integer.parseInt(ini("fps_overlay", "1")); } catch (Exception ignored) { }
                v.addView(chips(new String[] { t("Off"), "FPS", t("Detailed") }, Math.max(0, Math.min(2, ov)), i -> { setIni("fps_overlay", "video", String.valueOf(i)); show(3); }));
                break;
            }
            case 2: {
                v.addView(text(t("On-screen controls"), 14, SUB, false));
                v.addView(chips(new String[] { t("Hidden"), t("Visible") }, ini("virtual_pad", "1").equals("0") ? 0 : 1, i -> { setIni("virtual_pad", "input", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Size"), 14, SUB, false));
                float[] sizes = { 0.8f, 1f, 1.25f, 1.5f };
                float curSize = 1f;
                try { curSize = Float.parseFloat(padExtra("size", "1")); } catch (Exception ignored) { }
                int zi = 1;
                for (int i = 0; i < sizes.length; i++) if (Math.abs(sizes[i] - curSize) < 0.02f) zi = i;
                v.addView(chips(new String[] { t("Small"), t("Normal"), t("Large"), t("Very large") }, zi, i -> { setPadExtra("size", String.valueOf(sizes[i])); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Vibration on button press"), 14, SUB, false));
                int hv = 1;
                try { hv = Integer.parseInt(padExtra("haptic", "1")); } catch (Exception ignored) { }
                v.addView(chips(new String[] { t("Off"), t("Soft"), t("Strong") }, Math.max(0, Math.min(2, hv)), i -> { setPadExtra("haptic", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Hide by themselves after 5 seconds idle"), 14, SUB, false));
                v.addView(chips(new String[] { t("No"), t("Yes") }, padExtra("autohide", "1").equals("0") ? 0 : 1, i -> { setPadExtra("autohide", String.valueOf(i)); show(3); }));
                v.addView(spacer(10));
                v.addView(text(t("Controller: A/B and X/Y buttons"), 14, SUB, false));
                v.addView(chips(new String[] { t("Normal"), t("Swapped") }, ini("swap_face_buttons", "0").equals("1") ? 1 : 0, i -> { setIni("swap_face_buttons", "input", String.valueOf(i)); show(3); }));
                TextView pn = text(t("With a controller connected the on-screen controls hide by themselves. The layout of each button is edited inside the game (OPTIONS)."), 13, SUB, false);
                pn.setPadding(0, dp(10), 0, 0);
                v.addView(pn);
                break;
            }
            case 3: {
                v.addView(text(t("Launcher language"), 14, SUB, false));
                v.addView(chips(LANGS, lang, i -> { lang = i; setIni("launcher_language", "launcher", LANG_CODES[i]); build(); }));
                break;
            }
            case 4: {
                TextView d = text(driverName() + (GpuSettings.ladder(this) > 0 ? " · " + t("Automatic recovery") + " " + GpuSettings.ladder(this) : ""), 14, SUB, false);
                d.setPadding(0, dp(4), 0, 0);
                v.addView(d);
                v.addView(button(t("Change the driver"), false, () -> startActivity(new Intent(this, DriverActivity.class))));
                if (GpuSettings.ladder(this) > 0 || GpuSettings.state(this).startsWith("starting"))
                    v.addView(button(t("Back to the normal setup"), false, () -> {
                        GpuSettings.setLadder(this, 0);
                        GpuSettings.setState(this, "ok");
                        show(3);
                    }));
                break;
            }
            default: {
                TextView rt = text(t("If the game fails, the log is sent to the developers (phone model and log, no passwords or emails)."), 14, SUB, false);
                rt.setPadding(0, dp(4), 0, 0);
                v.addView(rt);
                Boolean cons = LogUpload.consent(this);
                v.addView(chips(new String[] { t("Don't send"), t("Send") }, Boolean.TRUE.equals(cons) ? 1 : 0, i -> { LogUpload.setConsent(this, i == 1); show(3); }));
                break;
            }
        }
        body.addView(v);
    }

    // ---- Install
    long size(File f) {
        long n = 0;
        File[] k = f.listFiles();
        if (k == null) return f.length();
        for (File x : k) n += x.isDirectory() ? size(x) : x.length();
        return n;
    }

    void installTab() {
        boolean ok = installed();
        LinearLayout c = card();
        c.addView(text(ok ? t("Game installed") : t("Not installed yet"), 20, ok ? OK : TEXT, true));
        c.addView(spacer(6));
        String base = "content/0000000000000000/4156091D/";
        String[][] parts = {
            { "Base game (multiplayer)", "extracted/game/default.xex" },
            { "Base game (zombies)", "extracted/game/default_zm.xex" },
            { "Title update (multiplayer)", base + "000B0000/tu00000001_00000000/default.xexp" },
            { "Title update (zombies)", base + "000B0000/tu00000001_00000000/default_zm.xexp" },
            { "Compatibility Pack 1", "private/mp/default_patched.xex" },
            { "Compatibility Pack 2", "private/zm/default_patched.xex" },
            { "DLC 1: Awakening", base + "00000002/A92CACF8DF6D9DB1C32970035A6B8B63B09C2F1641" },
            { "DLC 2: The Giant", base + "00000002/4FD64D1A99FF002F54CEE0FE922808E1D2D21A5341" } };
        for (String[] p : parts) {
            boolean have = data(p[1]).exists();
            LinearLayout r = new LinearLayout(this);
            r.setPadding(0, dp(5), 0, dp(5));
            r.setGravity(Gravity.CENTER_VERTICAL);
            TextView mark = text(have ? "✓" : "✗", 17, have ? OK : ERR, true);
            mark.setGravity(Gravity.CENTER);
            r.addView(mark, new LinearLayout.LayoutParams(dp(28), -2));
            r.addView(text(t(p[0]), 14.5f, have ? TEXT : SUB, false), new LinearLayout.LayoutParams(0, -2, 1f));
            r.addView(text(have ? t("installed") : t("missing"), 13, have ? SUB : ERR, false));
            c.addView(r);
        }
        LinearLayout right = new LinearLayout(this);
        right.setOrientation(LinearLayout.VERTICAL);
        LinearLayout a = card();
        a.addView(text(t("Actions"), 17, TEXT, true));
        a.addView(button(ok ? t("Repair or reinstall") : t("Install"), !ok, () -> startActivity(new Intent(this, InstallerActivity.class).putExtra("mode", "launcher"))));
        right.addView(a);
        LinearLayout s = card();
        s.addView(text(t("Space"), 17, TEXT, true));
        s.addView(spacer(6));
        new Thread(() -> {
            long n = size(Installer.dataDir(this));
            ui.post(() -> { if (tab == 4) line(s, t("Occupied by the game"), String.format("%.1f GB", n / 1e9)); });
        }).start();
        right.addView(s);
        LinearLayout i = card();
        i.addView(text(t("About"), 17, TEXT, true));
        i.addView(spacer(6));
        line(i, t("Version"), LogUpload.version(this));
        line(i, t("Phone"), Build.MANUFACTURER + " " + Build.MODEL);
        right.addView(i);
        right.setLayoutParams(new LinearLayout.LayoutParams(-1, -2));
        c.setLayoutParams(new LinearLayout.LayoutParams(-1, -2));
        pair(c, right);
    }
}
