
export function renderCredits(lang,heading,link,esc){
  const title=['Acknowledgements','Благодарности'][lang]
  const intro=[
    'Thank you to the authors, maintainers and contributors whose code, documentation and test files helped us build WCX-Observer.',
    'Спасибо всем, кто писал и сопровождал код, описывал форматы и публиковал тестовые файлы. Ваши работы помогли нам создать WCX-Observer.'
  ][lang]
  let html=`<section id="credits"><h2>${title}</h2><p>${intro}</p>`
  let rst=heading(title,'-')+intro+'\n\n'
  for(const group of credits){
    html+='<h3>'+esc(group[lang])+'</h3>'
    rst+=heading(group[lang],'~')
    for(const entry of group[2]){
      const [name,url]=entry, text=entry[2+lang]
      const label=url?`<a href="${url}">${esc(name)} ↗</a>`:esc(name)
      html+=`<div class="ack"><h4>${label}</h4><p>${esc(text)}</p></div>`
      rst+=(url?link(name,url):'**'+name+'**')+'\n\n'+text+'\n\n'
    }
  }
  return {title,html:html+'</section>',rst}
}
const credits = [
  ['Original plugin and platform','Исходный плагин и платформа',[
    ['DEB for Total Commander','https://github.com/nr084/wcx-observer/blob/main/NOTICE.txt',
      'Alexandre Maximov (2002) and Konstantin Vlasov (2012) wrote the original DEB plugin. Its reader is still part of WCX-Observer.',
      'Alexandre Maximov (2002) и Konstantin Vlasov (2012) создали исходный плагин DEB. Его обработчик по-прежнему входит в WCX-Observer.'],
    ['Total Commander','https://www.ghisler.com/',
      'Christian Ghisler and Ghisler Software created Total Commander and the WCX interface. We used the WCX 2.21 SE reference to integrate browsing, search and extraction.',
      'Christian Ghisler и Ghisler Software создали Total Commander и интерфейс WCX. При реализации просмотра, поиска и извлечения файлов мы опирались на справочник WCX 2.21 SE.'],
    ['Windows','https://learn.microsoft.com/windows/',
      'Microsoft provides the Windows Installer and Cabinet APIs, the MSIX and PST specifications, and IMAPI for our optical disc tests.',
      'Microsoft предоставила интерфейсы Windows Installer и Cabinet, спецификации MSIX и PST, а также IMAPI для проверки оптических образов.']
  ]],
  ['Libraries in the plugin','Библиотеки в составе плагина',[
    ['StormLib','https://github.com/ladislav-zezula/StormLib',
      'Ladislav Zezula and contributors made it possible to list and extract Blizzard MPQ archives. We use the copy distributed with Observer.',
      'Ladislav Zezula и участники StormLib создали библиотеку для просмотра и извлечения архивов Blizzard MPQ. Мы используем её версию из проекта Observer.'],
    ['7-Zip 26.06 & LZMA SDK','https://github.com/ip7z/7zip/releases/tag/26.06',
      'Igor Pavlov and the 7-Zip contributors wrote the LZMA and LZMA2 decoders and the handlers we use for NSIS, UDF, LZH, virtual disks and filesystems. The LZFSE decoder in 7-Zip draws on work by Apple.',
      'Igor Pavlov и участники 7-Zip разработали декодеры LZMA и LZMA2, а также обработчики NSIS, UDF, LZH, виртуальных дисков и файловых систем. В декодере LZFSE из состава 7-Zip использованы разработки Apple.'],
    ['zlib & blast','https://github.com/madler/zlib',
      'Jean-loup Gailly and Mark Adler created zlib for Deflate, gzip and zlib streams. Mark Adler also wrote blast, which we use to decompress PKWARE DCL data in installers.',
      'Jean-loup Gailly и Mark Adler создали zlib для работы с потоками Deflate, gzip и zlib. Mark Adler также написал blast, с помощью которого мы распаковываем данные PKWARE DCL в установщиках.'],
    ['bzip2','https://sourceware.org/bzip2/',
      'Julian R. Seward and the bzip2 contributors wrote libbzip2, which decodes compressed blocks in ISZ and DMG images.',
      'Julian R. Seward и участники bzip2 разработали libbzip2. С её помощью плагин распаковывает сжатые блоки образов ISZ и DMG.'],
    ['libudfread','https://code.videolan.org/videolan/libudfread',
      'Petri Hintukainen, the VLC authors and VideoLAN provide a second way to read UDF directory trees when the first reader cannot open a disc.',
      'Petri Hintukainen, авторы VLC и команда VideoLAN создали библиотеку, которая помогает прочитать дерево каталогов UDF, если основной обработчик не смог открыть диск.']
  ]],
  ['Format research and documentation','Изучение форматов и документация',[
    ['Observer for FAR','https://github.com/lazyhamster/Observer',
      'Ariman and the Observer contributors published the modules we consulted to understand installer layouts, game archives and the range of supported containers.',
      'Ariman и участники Observer опубликовали исходники модулей, по которым мы сверяли структуру установщиков, игровых архивов и перечень поддерживаемых контейнеров.'],
    ['TotalObserver','https://totalcmd.net/plugins/totalobserver',
      'Egor Vlaznev brought Observer modules to Total Commander. We studied the plugin interface and module configuration in version 1.2.0.',
      'Egor Vlaznev адаптировал модули Observer для Total Commander. Мы изучили интерфейс плагина и конфигурацию модулей версии 1.2.0.'],
    ['HLLib & Egosoft','',
      'Ryan Gregg’s HLLib helped us interpret Valve archive structures. Egosoft documented the relationship between CAT catalogs and DAT files.',
      'Библиотека HLLib, которую разработал Ryan Gregg, помогла разобраться в структуре архивов Valve. Egosoft описала связь каталогов CAT с файлами DAT.'],
    ['Linux, OSDev & Apple','',
      'Linux kernel contributors documented ext4 and the ISO and High Sierra structures. The OSDev community explained El Torito boot catalogs. Apple published the HFS Plus volume specification.',
      'Разработчики ядра Linux описали ext4 и структуры ISO и High Sierra. Сообщество OSDev объяснило устройство загрузочных каталогов El Torito. Apple опубликовала спецификацию томов HFS Plus.'],
    ['RPM, libarchive & Linux packages','',
      'The RPM and libarchive teams documented RPM tags and CPIO. We consulted work by the AppImage, Flatpak, OSTree, Alpine apk-tools and Snap teams, as well as documentation from Arch Linux, Void Linux and Gentoo.',
      'Команды RPM и libarchive описали теги RPM и формат CPIO. Мы обращались к работам авторов AppImage, Flatpak, OSTree, Alpine apk-tools и Snap, а также к материалам Arch Linux, Void Linux и Gentoo.'],
    ['PDF Association & Mozilla PDF.js','https://pdfa.org/files-inside-pdf/',
      'The PDF Association explained how PDFs reference embedded files. The Mozilla PDF.js contributors published sample documents we used to check attachments and annotations.',
      'PDF Association описала механизм ссылок на вложенные файлы в PDF. На примерах из коллекции Mozilla PDF.js мы проверяли вложения и аннотации.']
  ]],
  ['Development and testing','Разработка и тестирование',[
    ['LLVM-MinGW','https://github.com/mstorsjo/llvm-mingw',
      'Martin Storsjö and the LLVM-MinGW, LLVM, Clang and MinGW-w64 communities provide the tools behind both Windows editions of the plugin.',
      'Martin Storsjö и сообщества LLVM-MinGW, LLVM, Clang и MinGW-w64 создали инструменты, которыми подготовлены обе версии плагина для Windows.'],
    ['WCX-HA','https://github.com/nr084/WCX-HA',
      'The WCX-HA sources provide the read-only HA decoder embedded in this release.',
      'Исходники WCX-HA предоставляют встроенный декодер архивов HA только для чтения.'],
    ['LLVM-MinGW XP','https://github.com/mon/llvm-mingw-xp',
      'The separate 32-bit XP edition uses the MSVCRT toolchain maintained by mon and the LLVM-MinGW XP contributors.',
      'Для отдельной 32-битной версии под XP используются инструменты с поддержкой MSVCRT, которые развивают mon и участники LLVM-MinGW XP.'],
    ['pycdlib','https://github.com/clalancette/pycdlib',
      'Chris Lalancette and the pycdlib contributors made it possible to generate the UDF 2.60 image used in our tests.',
      'Chris Lalancette и участники pycdlib создали библиотеку, с помощью которой мы подготовили тестовый образ UDF 2.60.']
  ]]
]
