# Пип — питомец в брелоке

Пип живёт в круглом брелоке с экраном: смотрит на тебя, радуется, обижается, засыпает, просит погулять и поесть.
Ещё он показывает уведомления с iPhone, управляет музыкой, бывает бейджем, QR-визиткой, пультом для презентаций,
шумомером, и в нём есть мини-игры.

*English below.*

## Что нужно

- **Брелок Waveshare ESP32-S3-Touch-AMOLED-1.75C** (продаётся на AliExpress, Amazon и у Waveshare).
- **Кабель USB-C**, который передаёт данные (не «только для зарядки»).
- **Компьютер** с Windows, macOS или Linux и браузер **Google Chrome** или **Microsoft Edge**.

## Как прошить своего Пипа (3 шага)

**Самый простой путь:** открой в Chrome или Edge **https://novikovvisuals.github.io/Pip-KeyPet/**, подключи брелок
кабелем, нажми «Подключить по кабелю», затем вкладка **«Прошить / обновить»** → **«Прошить»**. Ничего скачивать не надо.

Без интернета — так:

1. **Скачай Пипа.** На этой странице нажми зелёную кнопку **Code → Download ZIP** и распакуй архив.
2. **Открой панель.** В распакованной папке дважды щёлкни файл для своей системы:
   - Windows — **`Pip-Windows.bat`**
   - macOS — **`Pip-Mac.command`** (если Mac не даёт открыть: правый клик → «Открыть» → «Открыть»)
   - Linux — **`Pip-Linux.sh`**

   Откроется панель Пипа в браузере.
3. **Прошей.** Подключи брелок кабелем, открой вкладку **«Прошить / обновить»**, нажми **«Прошить»**
   и выбери в списке **USB JTAG/serial**. Через минуту Пип проснётся.

Дальше на вкладке **«Настройки»** впиши своё имя для бейджа и свои ссылки для QR, выбери, через сколько Пип будет
засыпать, и включи или выключи то, что нужно. Всё сохраняется в самом брелоке. Там же в карточке **«Wi-Fi и погода»**
укажи город латиницей (например, `Tallinn`), название сети и пароль. Нажми **«Сохранить в Пипа»**: брелок сам подключится
к Wi-Fi, запросит прогноз и будет показывать его в приложении «Погода» на самом Пипе. Телефон не передаёт ему прогноз.

**iPhone:** Настройки → Bluetooth → Pip, затем подтверди код на брелоке верхней кнопкой. Разреши показывать
уведомления, когда iPhone спросит.

## Если что-то не так

- **Брелок не виден в списке.** Попробуй другой кабель или другой USB-порт. На Linux один раз выполни
  `sudo usermod -aG dialout $USER` и перезайди в систему.
- **Прошивка не начинается.** Зажми нижнюю кнопку брелока, коротко нажми верхнюю и отпусти нижнюю — брелок войдёт в
  режим прошивки. Нажми «Прошить» ещё раз.
- **Страница пишет, что браузер не подходит.** Открой её в Chrome или Edge: Safari и Firefox не умеют работать с USB.
- **Батарея быстро садится.** В настройках поставь «засыпать через 15–30 секунд»: экран и рисование лица — почти весь
  расход.

## Что умеет Пип

- **Характер:** около 45 эмоций; настроение складывается из еды, сна, игр, внимания и прогулок, времени суток и того,
  что с ним происходит. Гладь его, тряси, переворачивай экраном вниз, дуй на него, знакомь с людьми (нижняя кнопка).
- **Приложения:** часы, уход за Пипом, Quick QR, шумомер, бейдж, таймер, секундомер, фонарик, стиль, Bluetooth, погода с прямым подключением к Wi-Fi,
  уведомления, музыка, камера (кнопка спуска для iPhone), пульт для презентаций (листание, указка, скролл,
  перетаскивание) и игры: шарик, бесконечные крестики-нолики, шар-восьмёрка, монетка, кубик, лабиринт.
- **Энергосбережение:** засыпает сам, просыпается от касания, кнопки, если взять в руку, и при уведомлении.
- **Приватность:** уведомления по умолчанию скрыты до открытия; коды, пароли и банки не хранятся вообще.

### Связь с телефоном и компьютером

- **iPhone** работает без приложения: уведомления, звонки, музыка, время и кнопка спуска камеры — через системные Apple-сервисы.
- **Android и Windows** — через маленькое приложение **Pip Link** (`apps/android`, `apps/windows`): уведомления, звонки (Android), музыка и время. Без приложения остаются только пульт, медиа-клавиши и, на Android, кнопка громкости как затвор камеры: системного BLE-сервиса уведомлений в Android и Windows нет.
- Протокол связи описан в [docs/companion.md](docs/companion.md).

## Для разработчиков

`ui/` — переносимый C + LVGL 9.5, общий для трёх сборок: прошивки (ESP-IDF 5.5), симулятора в браузере и
консольного рекордера с проверками. Приложения-компаньоны для Android и Windows — в `apps/`. Подробности — в [CLAUDE.md](CLAUDE.md).

```
git submodule update --init                                     # LVGL
cmake -S sim -B build -G Ninja && cmake --build build && python3 sim/check.py   # симулятор и проверки
emcmake cmake -S sim -B build-web -G Ninja && cmake --build build-web && python3 sim/serve.py   # веб-симулятор
. ~/esp/esp-idf/export.sh && firmware/flash.sh                  # своя сборка на плату, с логом
tools/release.sh                                                # прошивка для панели: docs/firmware/firmware.js
```

Панель — это `docs/index.html` (настройки и прошивка, Web Serial и Web Bluetooth прямо из браузера) и
`docs/debug.html` (дерево эмоций, история, показ эмоций, ручки правил, режим разработчика).

---

## English

**Pip** is a pet living in a round keychain (Waveshare ESP32-S3-Touch-AMOLED-1.75C). Easiest: open
**https://novikovvisuals.github.io/Pip-KeyPet/** in Chrome or Edge. Offline: download this
repository as a ZIP, unzip, double-click `Pip-Windows.bat`, `Pip-Mac.command` or `Pip-Linux.sh`, plug the keychain in
with a USB-C data cable, open **«Прошить / обновить»** (Flash / update) and press **«Прошить»** (Flash), choosing
**USB JTAG/serial**. Chrome or Edge is required (Web Serial). Settings — your badge name, your QR links, sleep timer,
brightness, sounds and reactions — are on the **«Настройки»** (Settings) tab and are stored on the keychain. The same tab has **Wi-Fi & Weather**: enter a Latin-letter city, Wi-Fi name and password; Pip connects directly and shows the forecast on-device, without relaying it through the phone.

## Лицензия / License

MIT — см. [LICENSE](LICENSE).

## Благодарности / Credits

[LVGL](https://lvgl.io) (MIT), [esptool-js](https://github.com/espressif/esptool-js) (Apache-2.0),
шрифты JetBrains Mono и IBM Plex Mono (SIL OFL), иконки [Font Awesome Free](https://fontawesome.com) (SIL OFL / CC BY 4.0).
