class_name ApkImport
## Импорт ресурсов из APK пользователя в user://data (порт tools/import_apk.py): .dat — XML, зашифрованный XOR 0x86;
## шрифты (Font/*.dat) — открытый текст. Ресурсы игры не распространяются, импорт идёт при первом запуске.

const XOR_KEY := 0x86
const PREFIX := "assets/res/"
const OUT := "user://data"


static func decode_dat(raw: PackedByteArray) -> PackedByteArray:
	var n := raw.size()
	var text := PackedByteArray()
	text.resize(n)
	for i in n:
		text[i] = raw[i] ^ XOR_KEY
	# Хвост из 4 байт после корневого элемента может сам содержать '>': режем по последнему закрывающему тегу.
	var last := -1
	for i in range(n - 2, -1, -1):
		if text[i] == 0x3C and text[i + 1] == 0x2F:  # "</"
			last = i
			break
	if last < 0:
		return text
	var end := last
	while end < n and text[end] != 0x3E:  # ">"
		end += 1
	var out := text.slice(0, end + 1)
	out.append(0x0A)
	return out


static func normalize_xml(raw: PackedByteArray) -> PackedByteArray:
	var bom := raw.size() >= 3 and raw[0] == 0xEF and raw[1] == 0xBB and raw[2] == 0xBF
	var out := raw.get_string_from_utf8().replace("\r\n", "\n").replace("\r", "\n").to_utf8_buffer()
	if bom:  # get_string_from_utf8 съедает BOM — возвращаем, как в Python-импортёре
		out = PackedByteArray([0xEF, 0xBB, 0xBF]) + out
	return out


## Список файлов APK, которые нужны игре.
static func list(zip: ZIPReader) -> PackedStringArray:
	var res := PackedStringArray()
	for f in zip.get_files():
		if f.begins_with(PREFIX) and not f.ends_with("/"):
			res.append(f)
	return res


static func is_installed() -> bool:
	return FileAccess.file_exists(OUT + "/.installed")


## Распаковывает APK; между файлами отдаёт кадр и сообщает прогресс (done, total). Возвращает число файлов или -1.
static func run(apk: String, tree: SceneTree, progress: Callable) -> int:
	var zip := ZIPReader.new()
	if zip.open(apk) != OK:
		return -1
	var files := list(zip)
	if files.is_empty():
		zip.close()
		return -1
	DirAccess.make_dir_recursive_absolute(OUT)
	var count := 0
	for f in files:
		var rel := f.substr(PREFIX.length())
		var raw := zip.read_file(f)
		var ext := rel.get_extension()
		if ext == "dat" and not rel.begins_with("Font/"):
			rel = rel.get_basename() + ".xml"
			raw = normalize_xml(decode_dat(raw))
		elif ext == "xml":
			raw = normalize_xml(raw)
		var dst := OUT + "/" + rel
		DirAccess.make_dir_recursive_absolute(dst.get_base_dir())
		var fa := FileAccess.open(dst, FileAccess.WRITE)
		if fa == null:
			zip.close()
			return -1
		fa.store_buffer(raw)
		fa.close()
		count += 1
		if count % 20 == 0:
			progress.call(count, files.size())
			await tree.process_frame
	zip.close()
	var mark := FileAccess.open(OUT + "/.installed", FileAccess.WRITE)
	mark.store_string(str(count))
	mark.close()
	return count
