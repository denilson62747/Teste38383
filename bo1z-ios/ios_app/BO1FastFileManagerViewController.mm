#if defined(__APPLE__) && defined(__OBJC__)
#import "BO1FastFileManagerViewController.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <CoreGraphics/CoreGraphics.h>
#include <string.h>

// ============================================================================
// Wrappers Objective-C ARC (sem structs C++ em __block ou @property assign)
// ============================================================================

@interface BO1FastFileEntryItem : NSObject {
    BO1FastFileAnalysisEntry _entry;
}
@property (nonatomic, readonly) const BO1FastFileAnalysisEntry *entryPointer;
- (instancetype)initWithEntry:(const BO1FastFileAnalysisEntry *)entry;
- (void)analyzeFileAtPath:(const char *)filepath displayName:(const char *)displayName;
@end

@implementation BO1FastFileEntryItem

- (instancetype)init {
    self = [super init];
    if (self) {
        memset(&_entry, 0, sizeof(_entry));
    }
    return self;
}

- (instancetype)initWithEntry:(const BO1FastFileAnalysisEntry *)entry {
    self = [super init];
    if (self) {
        if (entry) {
            _entry = *entry;
        } else {
            memset(&_entry, 0, sizeof(_entry));
        }
    }
    return self;
}

- (const BO1FastFileAnalysisEntry *)entryPointer {
    return &_entry;
}

- (void)analyzeFileAtPath:(const char *)filepath displayName:(const char *)displayName {
    FFM_AnalyzeSingleFile(filepath, displayName, &_entry);
}

@end

@interface BO1FastFileCandidate : NSObject
@property (nonatomic, strong) NSURL *url;
@property (nonatomic, copy) NSString *relativeName;
@end

@implementation BO1FastFileCandidate
@end

static NSString *FFMFormatBytes(uint64_t bytes) {
    if (bytes < 1024ull) {
        return [NSString stringWithFormat:@"%llu B", (unsigned long long)bytes];
    } else if (bytes < 1024ull * 1024ull) {
        return [NSString stringWithFormat:@"%.1f KB (%llu B)", (double)bytes / 1024.0, (unsigned long long)bytes];
    } else {
        return [NSString stringWithFormat:@"%.2f MB (%llu B)", (double)bytes / (1024.0 * 1024.0), (unsigned long long)bytes];
    }
}

// ============================================================================
// Cabecalho de Secao da Tabela (compativel iOS 15+ sem textLabel depreciado)
// ============================================================================

@interface BO1FastFileSectionHeaderView : UITableViewHeaderFooterView
@property (nonatomic, strong) UILabel *sectionTitleLabel;
@end

@implementation BO1FastFileSectionHeaderView

- (instancetype)initWithReuseIdentifier:(NSString *)reuseIdentifier {
    self = [super initWithReuseIdentifier:reuseIdentifier];
    if (self) {
        self.contentView.backgroundColor = [UIColor colorWithRed:0.10 green:0.14 blue:0.21 alpha:1.0];

        _sectionTitleLabel = [[UILabel alloc] init];
        _sectionTitleLabel.translatesAutoresizingMaskIntoConstraints = NO;
        _sectionTitleLabel.textColor = [UIColor colorWithRed:0.78 green:0.88 blue:1.0 alpha:1.0];
        _sectionTitleLabel.font = [UIFont monospacedSystemFontOfSize:11.5 weight:UIFontWeightBold];
        [self.contentView addSubview:_sectionTitleLabel];

        [NSLayoutConstraint activateConstraints:@[
            [_sectionTitleLabel.leadingAnchor constraintEqualToAnchor:self.contentView.leadingAnchor constant:14.0],
            [_sectionTitleLabel.trailingAnchor constraintEqualToAnchor:self.contentView.trailingAnchor constant:-14.0],
            [_sectionTitleLabel.centerYAnchor constraintEqualToAnchor:self.contentView.centerYAnchor]
        ]];
    }
    return self;
}

@end

// ============================================================================
// Tela de Detalhes Individuais de Um Arquivo
// ============================================================================

@interface BO1FastFileDetailViewController : UIViewController
@property (nonatomic, strong) BO1FastFileEntryItem *entryItem;
@end

@implementation BO1FastFileDetailViewController

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor colorWithRed:0.05 green:0.07 blue:0.10 alpha:1.0];

    BO1FastFileAnalysisEntry fallbackEntry;
    memset(&fallbackEntry, 0, sizeof(fallbackEntry));
    const BO1FastFileAnalysisEntry *ep = self.entryItem ? self.entryItem.entryPointer : nullptr;
    const BO1FastFileAnalysisEntry &e = ep ? *ep : fallbackEntry;

    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;

    UIView *header = [[UIView alloc] init];
    header.translatesAutoresizingMaskIntoConstraints = NO;
    header.backgroundColor = [UIColor colorWithRed:0.09 green:0.12 blue:0.18 alpha:1.0];
    [self.view addSubview:header];

    UILabel *titleLbl = [[UILabel alloc] init];
    titleLbl.translatesAutoresizingMaskIntoConstraints = NO;
    const char *titleName = e.filename[0] ? e.filename : "(arquivo)";
    titleLbl.text = [NSString stringWithFormat:@"Detalhes: %s", titleName];
    titleLbl.textColor = [UIColor whiteColor];
    titleLbl.font = [UIFont systemFontOfSize:16.0 weight:UIFontWeightBold];
    titleLbl.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [header addSubview:titleLbl];

    UIButton *closeBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    closeBtn.translatesAutoresizingMaskIntoConstraints = NO;
    closeBtn.backgroundColor = [UIColor colorWithRed:0.52 green:0.20 blue:0.22 alpha:1.0];
    closeBtn.layer.cornerRadius = 8.0;
    [closeBtn setTitle:@"Fechar" forState:UIControlStateNormal];
    [closeBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    closeBtn.titleLabel.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightSemibold];
    [closeBtn addTarget:self action:@selector(onClosePressed) forControlEvents:UIControlEventTouchUpInside];
    [header addSubview:closeBtn];

    UITextView *tv = [[UITextView alloc] init];
    tv.translatesAutoresizingMaskIntoConstraints = NO;
    tv.editable = NO;
    tv.selectable = YES;
    tv.backgroundColor = [UIColor colorWithRed:0.04 green:0.05 blue:0.08 alpha:1.0];
    tv.textColor = [UIColor colorWithRed:0.90 green:0.95 blue:1.0 alpha:1.0];
    tv.font = [UIFont monospacedSystemFontOfSize:12.0 weight:UIFontWeightRegular];
    tv.layer.cornerRadius = 10.0;
    tv.layer.borderWidth = 1.0;
    tv.layer.borderColor = [UIColor colorWithRed:0.20 green:0.32 blue:0.46 alpha:0.65].CGColor;
    tv.textContainerInset = UIEdgeInsetsMake(12, 12, 12, 12);
    [self.view addSubview:tv];

    NSString *classStr = e.is_fastfile ? @"FastFile BO1 (IWff / TAff)" : @"Arquivo nao reconhecido (nao FastFile)";
    NSString *verStr = e.version > 0 ? [NSString stringWithFormat:@"%u (0x%X)", e.version, e.version] : @"N/A";
    NSString *overallStr = e.overall_valid ? @"VALIDO (pronto para carga)" : @"INVALIDO / REJEITADO";

    tv.text = [NSString stringWithFormat:
        @"NOME E TAMANHO\n"
        @"  Nome                 : %s\n"
        @"  Tamanho              : %@\n"
        @"  Classificacao        : %@\n"
        @"  Resultado geral      : %@\n\n"
        @"IDENTIFICACAO DO CONTAINER\n"
        @"  Magic                : %s (0x%08X)\n"
        @"  Versao               : %@\n"
        @"  Comprimido           : %s\n"
        @"  Cifrado / Assinado   : %s\n\n"
        @"ETAPAS DA ANALISE\n"
        @"  Cabecalho reconhecido: %s (%s)\n"
        @"  Descompressao        : %s (%s)\n"
        @"  Estrutura interna    : %s (%s)\n"
        @"  Tamanho comprimido   : %u B\n"
        @"  Tamanho descomp.     : %u B\n"
        @"  XFile T5 size        : %u B\n"
        @"  CRC32 calc / esp     : 0x%08X / 0x%08X\n\n"
        @"ASSETS\n"
        @"  Assets declarados    : %u\n"
        @"  Assets registrados   : %u\n"
        @"  Script strings       : %u\n"
        @"  Dependencias         : %u\n\n"
        @"DIAGNOSTICO DE ERRO\n"
        @"  Codigo do erro       : %d (%s)\n"
        @"  Funcao responsavel   : %s\n"
        @"  Descricao tecnica    : %s\n\n"
        @"CAMINHO\n"
        @"  %s\n",
        e.filename[0] ? e.filename : "(desconhecido)",
        FFMFormatBytes(e.file_size),
        classStr,
        overallStr,
        e.magic_str[0] ? e.magic_str : "N/A", e.magic,
        verStr,
        e.is_compressed ? "SIM" : "NAO",
        e.is_encrypted_or_signed ? "SIM" : "NAO",
        e.header_recognized ? "SIM" : "NAO", e.header_status_label[0] ? e.header_status_label : "-",
        e.decompression_ok ? "SIM" : "NAO", e.decompression_status_label[0] ? e.decompression_status_label : "-",
        e.structure_valid ? "SIM" : "NAO", e.structure_status_label[0] ? e.structure_status_label : "-",
        e.compressed_size,
        e.uncompressed_size,
        e.xfile_size,
        e.computed_crc32, e.expected_crc32,
        e.declared_assets,
        e.registered_assets,
        e.script_string_count,
        e.depend_count,
        (int)e.error_code, FFM_ErrorCodeName(e.error_code),
        e.error_function[0] ? e.error_function : "-",
        e.error_description[0] ? e.error_description : "-",
        e.filepath[0] ? e.filepath : "-"
    ];

    [NSLayoutConstraint activateConstraints:@[
        [header.topAnchor constraintEqualToAnchor:safe.topAnchor],
        [header.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor],
        [header.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
        [header.heightAnchor constraintEqualToConstant:52.0],

        [closeBtn.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16.0],
        [closeBtn.centerYAnchor constraintEqualToAnchor:header.centerYAnchor],
        [closeBtn.widthAnchor constraintEqualToConstant:88.0],
        [closeBtn.heightAnchor constraintEqualToConstant:34.0],

        [titleLbl.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16.0],
        [titleLbl.trailingAnchor constraintEqualToAnchor:closeBtn.leadingAnchor constant:-12.0],
        [titleLbl.centerYAnchor constraintEqualToAnchor:header.centerYAnchor],

        [tv.topAnchor constraintEqualToAnchor:header.bottomAnchor constant:12.0],
        [tv.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16.0],
        [tv.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16.0],
        [tv.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-16.0]
    ]];
}

- (void)onClosePressed {
    [self dismissViewControllerAnimated:YES completion:nil];
}

@end

// ============================================================================
// Celula do FastFile Manager
// ============================================================================

@interface BO1FastFileManagerCell : UITableViewCell
@property (nonatomic, strong) UIView *statusBar;
@property (nonatomic, strong) UILabel *nameLabel;
@property (nonatomic, strong) UILabel *badgeLabel;
@property (nonatomic, strong) UILabel *metaLabel;
@property (nonatomic, strong) UILabel *errorLabel;
- (void)configureWithEntry:(const BO1FastFileAnalysisEntry *)entry;
@end

@implementation BO1FastFileManagerCell

- (instancetype)initWithStyle:(UITableViewCellStyle)style reuseIdentifier:(NSString *)reuseIdentifier {
    self = [super initWithStyle:style reuseIdentifier:reuseIdentifier];
    if (self) {
        self.backgroundColor = [UIColor colorWithRed:0.07 green:0.09 blue:0.13 alpha:1.0];
        self.selectionStyle = UITableViewCellSelectionStyleDefault;

        UIView *selectedBg = [[UIView alloc] init];
        selectedBg.backgroundColor = [UIColor colorWithRed:0.14 green:0.20 blue:0.30 alpha:1.0];
        self.selectedBackgroundView = selectedBg;

        _statusBar = [[UIView alloc] init];
        _statusBar.translatesAutoresizingMaskIntoConstraints = NO;
        _statusBar.layer.cornerRadius = 3.0;
        [self.contentView addSubview:_statusBar];

        _nameLabel = [[UILabel alloc] init];
        _nameLabel.translatesAutoresizingMaskIntoConstraints = NO;
        _nameLabel.textColor = [UIColor whiteColor];
        _nameLabel.font = [UIFont systemFontOfSize:13.5 weight:UIFontWeightBold];
        _nameLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
        [self.contentView addSubview:_nameLabel];

        _badgeLabel = [[UILabel alloc] init];
        _badgeLabel.translatesAutoresizingMaskIntoConstraints = NO;
        _badgeLabel.textColor = [UIColor whiteColor];
        _badgeLabel.font = [UIFont monospacedSystemFontOfSize:10.5 weight:UIFontWeightBold];
        _badgeLabel.textAlignment = NSTextAlignmentCenter;
        _badgeLabel.layer.cornerRadius = 5.0;
        _badgeLabel.layer.masksToBounds = YES;
        [self.contentView addSubview:_badgeLabel];

        _metaLabel = [[UILabel alloc] init];
        _metaLabel.translatesAutoresizingMaskIntoConstraints = NO;
        _metaLabel.textColor = [UIColor colorWithRed:0.74 green:0.84 blue:0.96 alpha:1.0];
        _metaLabel.font = [UIFont monospacedSystemFontOfSize:11.0 weight:UIFontWeightRegular];
        _metaLabel.numberOfLines = 1;
        [self.contentView addSubview:_metaLabel];

        _errorLabel = [[UILabel alloc] init];
        _errorLabel.translatesAutoresizingMaskIntoConstraints = NO;
        _errorLabel.textColor = [UIColor colorWithRed:0.94 green:0.78 blue:0.74 alpha:1.0];
        _errorLabel.font = [UIFont systemFontOfSize:11.0 weight:UIFontWeightRegular];
        _errorLabel.numberOfLines = 2;
        [self.contentView addSubview:_errorLabel];

        [NSLayoutConstraint activateConstraints:@[
            [_statusBar.leadingAnchor constraintEqualToAnchor:self.contentView.leadingAnchor constant:10.0],
            [_statusBar.topAnchor constraintEqualToAnchor:self.contentView.topAnchor constant:8.0],
            [_statusBar.bottomAnchor constraintEqualToAnchor:self.contentView.bottomAnchor constant:-8.0],
            [_statusBar.widthAnchor constraintEqualToConstant:5.0],

            [_badgeLabel.trailingAnchor constraintEqualToAnchor:self.contentView.trailingAnchor constant:-12.0],
            [_badgeLabel.topAnchor constraintEqualToAnchor:self.contentView.topAnchor constant:8.0],
            [_badgeLabel.widthAnchor constraintGreaterThanOrEqualToConstant:118.0],
            [_badgeLabel.heightAnchor constraintEqualToConstant:20.0],

            [_nameLabel.leadingAnchor constraintEqualToAnchor:_statusBar.trailingAnchor constant:10.0],
            [_nameLabel.trailingAnchor constraintEqualToAnchor:_badgeLabel.leadingAnchor constant:-8.0],
            [_nameLabel.topAnchor constraintEqualToAnchor:self.contentView.topAnchor constant:7.0],

            [_metaLabel.leadingAnchor constraintEqualToAnchor:_nameLabel.leadingAnchor],
            [_metaLabel.trailingAnchor constraintEqualToAnchor:self.contentView.trailingAnchor constant:-12.0],
            [_metaLabel.topAnchor constraintEqualToAnchor:_nameLabel.bottomAnchor constant:3.0],

            [_errorLabel.leadingAnchor constraintEqualToAnchor:_nameLabel.leadingAnchor],
            [_errorLabel.trailingAnchor constraintEqualToAnchor:self.contentView.trailingAnchor constant:-12.0],
            [_errorLabel.topAnchor constraintEqualToAnchor:_metaLabel.bottomAnchor constant:3.0],
            [_errorLabel.bottomAnchor constraintEqualToAnchor:self.contentView.bottomAnchor constant:-7.0]
        ]];
    }
    return self;
}

- (void)configureWithEntry:(const BO1FastFileAnalysisEntry *)e {
    if (!e) return;

    self.nameLabel.text = [NSString stringWithFormat:@"%s  (%@)",
                           e->filename[0] ? e->filename : "(arquivo)",
                           FFMFormatBytes(e->file_size)];

    UIColor *accent = nil;
    NSString *badgeText = nil;
    if (!e->is_fastfile) {
        accent = [UIColor colorWithRed:0.38 green:0.42 blue:0.48 alpha:1.0];
        badgeText = [NSString stringWithFormat:@"NAO FASTFILE (%d)", (int)e->error_code];
    } else if (e->overall_valid) {
        accent = [UIColor colorWithRed:0.14 green:0.58 blue:0.30 alpha:1.0];
        badgeText = @"VALIDO (COD 0)";
    } else if (e->error_code == FF_ERR_NO_SUPPORTED_ASSETS) {
        accent = [UIColor colorWithRed:0.74 green:0.48 blue:0.12 alpha:1.0];
        badgeText = [NSString stringWithFormat:@"0 REG (COD %d)", (int)e->error_code];
    } else {
        accent = [UIColor colorWithRed:0.74 green:0.20 blue:0.20 alpha:1.0];
        badgeText = [NSString stringWithFormat:@"ERRO COD %d", (int)e->error_code];
    }

    self.statusBar.backgroundColor = accent;
    self.badgeLabel.backgroundColor = accent;
    self.badgeLabel.text = [NSString stringWithFormat:@" %@ ", badgeText];

    self.metaLabel.text = [NSString stringWithFormat:@"Magic:%s v%u | Cab:%s Zlib:%s Est:%s | Assets:%u decl / %u reg",
                           e->magic_str[0] ? e->magic_str : "N/A",
                           e->version,
                           e->header_recognized ? "OK" : "NO",
                           e->decompression_ok ? "OK" : "NO",
                           e->structure_valid ? "OK" : "NO",
                           e->declared_assets,
                           e->registered_assets];

    if (e->overall_valid) {
        self.errorLabel.textColor = [UIColor colorWithRed:0.65 green:0.94 blue:0.74 alpha:1.0];
        self.errorLabel.text = [NSString stringWithUTF8String:e->error_description[0] ? e->error_description : "Integro"];
    } else {
        self.errorLabel.textColor = [UIColor colorWithRed:0.98 green:0.76 blue:0.72 alpha:1.0];
        self.errorLabel.text = [NSString stringWithFormat:@"Cod %d [%s]: %s",
                                (int)e->error_code,
                                e->error_function[0] ? e->error_function : "-",
                                e->error_description[0] ? e->error_description : "-"];
    }
}

@end

// ============================================================================
// Tela Principal: FASTFILE MANAGER
// ============================================================================

@interface BO1FastFileManagerViewController ()
@property (nonatomic, strong) UILabel *titleLabel;
@property (nonatomic, strong) UIButton *selectFolderButton;
@property (nonatomic, strong) UIButton *exportTxtButton;
@property (nonatomic, strong) UIButton *exportJsonButton;
@property (nonatomic, strong) UIButton *closeButton;
@property (nonatomic, strong) UIProgressView *progressView;
@property (nonatomic, strong) UILabel *progressLabel;
@property (nonatomic, strong) UISegmentedControl *filterSegmented;
@property (nonatomic, strong) UITableView *tableView;

@property (nonatomic, strong) dispatch_queue_t scanQueue;
@property (nonatomic, assign) uint64_t scanGenerationValue;
@property (nonatomic, copy) NSString *currentFolderName;
@property (nonatomic, assign) uint32_t totalFilesCount;
@property (nonatomic, assign) BOOL isScanning;
@property (nonatomic, strong) NSMutableArray<BO1FastFileEntryItem *> *allEntries;
@property (nonatomic, strong) NSMutableArray<BO1FastFileEntryItem *> *fastFileEntries;
@property (nonatomic, strong) NSMutableArray<BO1FastFileEntryItem *> *unrecognizedEntries;
@property (nonatomic, strong) NSMutableArray<BO1FastFileEntryItem *> *errorEntries;
@end

@implementation BO1FastFileManagerViewController

- (uint64_t)currentScanGeneration {
    @synchronized (self) {
        return self.scanGenerationValue;
    }
}

- (uint64_t)bumpScanGeneration {
    @synchronized (self) {
        self.scanGenerationValue += 1;
        return self.scanGenerationValue;
    }
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor colorWithRed:0.04 green:0.06 blue:0.09 alpha:1.0];
    self.scanQueue = dispatch_queue_create("org.bo1port.fastfilemanager.scan", DISPATCH_QUEUE_SERIAL);
    self.scanGenerationValue = 0;

    self.currentFolderName = @"Nenhuma pasta selecionada";
    self.allEntries = [NSMutableArray array];
    self.fastFileEntries = [NSMutableArray array];
    self.unrecognizedEntries = [NSMutableArray array];
    self.errorEntries = [NSMutableArray array];

    [self buildInterface];
    [self updateProgressAndFilterHeaders];
}

- (void)buildInterface {
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;

    UIView *topBar = [[UIView alloc] init];
    topBar.translatesAutoresizingMaskIntoConstraints = NO;
    topBar.backgroundColor = [UIColor colorWithRed:0.08 green:0.11 blue:0.17 alpha:1.0];
    [self.view addSubview:topBar];

    self.titleLabel = [[UILabel alloc] init];
    self.titleLabel.translatesAutoresizingMaskIntoConstraints = NO;
    self.titleLabel.text = @"FASTFILE MANAGER";
    self.titleLabel.textColor = [UIColor whiteColor];
    self.titleLabel.font = [UIFont systemFontOfSize:16.0 weight:UIFontWeightHeavy];
    [topBar addSubview:self.titleLabel];

    self.selectFolderButton = [UIButton buttonWithType:UIButtonTypeSystem];
    self.selectFolderButton.translatesAutoresizingMaskIntoConstraints = NO;
    self.selectFolderButton.backgroundColor = [UIColor colorWithRed:0.16 green:0.46 blue:0.78 alpha:1.0];
    self.selectFolderButton.layer.cornerRadius = 8.0;
    [self.selectFolderButton setTitle:@"Selecionar pasta" forState:UIControlStateNormal];
    [self.selectFolderButton setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    self.selectFolderButton.titleLabel.font = [UIFont systemFontOfSize:12.5 weight:UIFontWeightBold];
    self.selectFolderButton.accessibilityIdentifier = @"ffm_select_folder_button";
    [self.selectFolderButton addTarget:self action:@selector(onSelectFolderPressed) forControlEvents:UIControlEventTouchUpInside];
    [topBar addSubview:self.selectFolderButton];

    self.exportTxtButton = [UIButton buttonWithType:UIButtonTypeSystem];
    self.exportTxtButton.translatesAutoresizingMaskIntoConstraints = NO;
    self.exportTxtButton.backgroundColor = [UIColor colorWithRed:0.18 green:0.48 blue:0.42 alpha:1.0];
    self.exportTxtButton.layer.cornerRadius = 8.0;
    [self.exportTxtButton setTitle:@"TXT" forState:UIControlStateNormal];
    [self.exportTxtButton setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    self.exportTxtButton.titleLabel.font = [UIFont systemFontOfSize:12.0 weight:UIFontWeightBold];
    self.exportTxtButton.enabled = NO;
    self.exportTxtButton.alpha = 0.5;
    [self.exportTxtButton addTarget:self action:@selector(onExportTXTPressed:) forControlEvents:UIControlEventTouchUpInside];
    [topBar addSubview:self.exportTxtButton];

    self.exportJsonButton = [UIButton buttonWithType:UIButtonTypeSystem];
    self.exportJsonButton.translatesAutoresizingMaskIntoConstraints = NO;
    self.exportJsonButton.backgroundColor = [UIColor colorWithRed:0.24 green:0.42 blue:0.56 alpha:1.0];
    self.exportJsonButton.layer.cornerRadius = 8.0;
    [self.exportJsonButton setTitle:@"JSON" forState:UIControlStateNormal];
    [self.exportJsonButton setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    self.exportJsonButton.titleLabel.font = [UIFont systemFontOfSize:12.0 weight:UIFontWeightBold];
    self.exportJsonButton.enabled = NO;
    self.exportJsonButton.alpha = 0.5;
    [self.exportJsonButton addTarget:self action:@selector(onExportJSONPressed:) forControlEvents:UIControlEventTouchUpInside];
    [topBar addSubview:self.exportJsonButton];

    self.closeButton = [UIButton buttonWithType:UIButtonTypeSystem];
    self.closeButton.translatesAutoresizingMaskIntoConstraints = NO;
    self.closeButton.backgroundColor = [UIColor colorWithRed:0.52 green:0.20 blue:0.22 alpha:1.0];
    self.closeButton.layer.cornerRadius = 8.0;
    [self.closeButton setTitle:@"Fechar" forState:UIControlStateNormal];
    [self.closeButton setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    self.closeButton.titleLabel.font = [UIFont systemFontOfSize:12.0 weight:UIFontWeightBold];
    [self.closeButton addTarget:self action:@selector(onClosePressed) forControlEvents:UIControlEventTouchUpInside];
    [topBar addSubview:self.closeButton];

    self.progressView = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
    self.progressView.translatesAutoresizingMaskIntoConstraints = NO;
    self.progressView.progressTintColor = [UIColor colorWithRed:0.22 green:0.72 blue:0.48 alpha:1.0];
    self.progressView.trackTintColor = [UIColor colorWithRed:0.15 green:0.19 blue:0.26 alpha:1.0];
    [self.view addSubview:self.progressView];

    self.progressLabel = [[UILabel alloc] init];
    self.progressLabel.translatesAutoresizingMaskIntoConstraints = NO;
    self.progressLabel.textColor = [UIColor colorWithRed:0.84 green:0.91 blue:1.0 alpha:1.0];
    self.progressLabel.font = [UIFont monospacedSystemFontOfSize:11.5 weight:UIFontWeightMedium];
    self.progressLabel.numberOfLines = 2;
    [self.view addSubview:self.progressLabel];

    self.filterSegmented = [[UISegmentedControl alloc] initWithItems:@[
        @"Todos", @"FastFiles", @"Nao reconhecidos", @"Erros"
    ]];
    self.filterSegmented.translatesAutoresizingMaskIntoConstraints = NO;
    self.filterSegmented.selectedSegmentIndex = 0;
    self.filterSegmented.backgroundColor = [UIColor colorWithRed:0.10 green:0.14 blue:0.20 alpha:1.0];
    self.filterSegmented.selectedSegmentTintColor = [UIColor colorWithRed:0.20 green:0.42 blue:0.68 alpha:1.0];
    [self.filterSegmented setTitleTextAttributes:@{NSForegroundColorAttributeName: [UIColor colorWithWhite:0.78 alpha:1.0],
                                                   NSFontAttributeName: [UIFont systemFontOfSize:11.5 weight:UIFontWeightSemibold]}
                                        forState:UIControlStateNormal];
    [self.filterSegmented setTitleTextAttributes:@{NSForegroundColorAttributeName: [UIColor whiteColor],
                                                   NSFontAttributeName: [UIFont systemFontOfSize:11.5 weight:UIFontWeightBold]}
                                        forState:UIControlStateSelected];
    [self.filterSegmented addTarget:self action:@selector(onFilterChanged) forControlEvents:UIControlEventValueChanged];
    [self.view addSubview:self.filterSegmented];

    self.tableView = [[UITableView alloc] initWithFrame:CGRectMake(0.0, 0.0, 0.0, 0.0) style:UITableViewStylePlain];
    self.tableView.translatesAutoresizingMaskIntoConstraints = NO;
    self.tableView.backgroundColor = [UIColor colorWithRed:0.05 green:0.07 blue:0.10 alpha:1.0];
    self.tableView.separatorColor = [UIColor colorWithRed:0.16 green:0.22 blue:0.30 alpha:1.0];
    self.tableView.dataSource = self;
    self.tableView.delegate = self;
    self.tableView.estimatedRowHeight = 76.0;
    self.tableView.rowHeight = UITableViewAutomaticDimension;
    [self.tableView registerClass:[BO1FastFileManagerCell class] forCellReuseIdentifier:@"FFMCell"];
    [self.tableView registerClass:[BO1FastFileSectionHeaderView class] forHeaderFooterViewReuseIdentifier:@"FFMSectionHeader"];
    [self.view addSubview:self.tableView];

    [NSLayoutConstraint activateConstraints:@[
        [topBar.topAnchor constraintEqualToAnchor:safe.topAnchor],
        [topBar.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor],
        [topBar.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
        [topBar.heightAnchor constraintEqualToConstant:52.0],

        [self.titleLabel.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:14.0],
        [self.titleLabel.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.titleLabel.trailingAnchor constraintLessThanOrEqualToAnchor:self.selectFolderButton.leadingAnchor constant:-8.0],

        [self.closeButton.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-14.0],
        [self.closeButton.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.closeButton.widthAnchor constraintEqualToConstant:72.0],
        [self.closeButton.heightAnchor constraintEqualToConstant:34.0],

        [self.exportJsonButton.trailingAnchor constraintEqualToAnchor:self.closeButton.leadingAnchor constant:-8.0],
        [self.exportJsonButton.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.exportJsonButton.widthAnchor constraintEqualToConstant:62.0],
        [self.exportJsonButton.heightAnchor constraintEqualToConstant:34.0],

        [self.exportTxtButton.trailingAnchor constraintEqualToAnchor:self.exportJsonButton.leadingAnchor constant:-8.0],
        [self.exportTxtButton.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.exportTxtButton.widthAnchor constraintEqualToConstant:58.0],
        [self.exportTxtButton.heightAnchor constraintEqualToConstant:34.0],

        [self.selectFolderButton.trailingAnchor constraintEqualToAnchor:self.exportTxtButton.leadingAnchor constant:-10.0],
        [self.selectFolderButton.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.selectFolderButton.widthAnchor constraintEqualToConstant:136.0],
        [self.selectFolderButton.heightAnchor constraintEqualToConstant:34.0],

        [self.progressView.topAnchor constraintEqualToAnchor:topBar.bottomAnchor constant:8.0],
        [self.progressView.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:14.0],
        [self.progressView.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-14.0],

        [self.progressLabel.topAnchor constraintEqualToAnchor:self.progressView.bottomAnchor constant:6.0],
        [self.progressLabel.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:14.0],
        [self.progressLabel.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-14.0],

        [self.filterSegmented.topAnchor constraintEqualToAnchor:self.progressLabel.bottomAnchor constant:8.0],
        [self.filterSegmented.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:14.0],
        [self.filterSegmented.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-14.0],
        [self.filterSegmented.heightAnchor constraintEqualToConstant:30.0],

        [self.tableView.topAnchor constraintEqualToAnchor:self.filterSegmented.bottomAnchor constant:8.0],
        [self.tableView.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
        [self.tableView.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [self.tableView.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor]
    ]];
}

- (void)onClosePressed {
    [self bumpScanGeneration];
    void (^closeBlock)(void) = self.onCloseHandler;
    [self dismissViewControllerAnimated:YES completion:^{
        if (closeBlock) closeBlock();
    }];
}

- (void)onSelectFolderPressed {
    UIDocumentPickerViewController *picker =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeFolder]];
    picker.delegate = self;
    picker.allowsMultipleSelection = NO;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)onFilterChanged {
    [self.tableView reloadData];
}

- (void)updateProgressAndFilterHeaders {
    NSUInteger totalAll = [self.allEntries count];
    NSUInteger totalFF = [self.fastFileEntries count];
    NSUInteger totalUnrec = [self.unrecognizedEntries count];
    NSUInteger totalErr = [self.errorEntries count];

    [self.filterSegmented setTitle:[NSString stringWithFormat:@"Todos (%lu)", (unsigned long)totalAll] forSegmentAtIndex:0];
    [self.filterSegmented setTitle:[NSString stringWithFormat:@"FastFiles (%lu)", (unsigned long)totalFF] forSegmentAtIndex:1];
    [self.filterSegmented setTitle:[NSString stringWithFormat:@"Nao rec. (%lu)", (unsigned long)totalUnrec] forSegmentAtIndex:2];
    [self.filterSegmented setTitle:[NSString stringWithFormat:@"Erros (%lu)", (unsigned long)totalErr] forSegmentAtIndex:3];

    BOOL canExport = (!self.isScanning && totalAll > 0);
    self.exportTxtButton.enabled = canExport;
    self.exportTxtButton.alpha = canExport ? 1.0 : 0.45;
    self.exportJsonButton.enabled = canExport;
    self.exportJsonButton.alpha = canExport ? 1.0 : 0.45;

    if (self.totalFilesCount == 0 && !self.isScanning) {
        self.progressView.progress = 0.0f;
        self.progressLabel.text = [NSString stringWithFormat:@"Pasta: %@ | Toque em \"Selecionar pasta\" para analisar 1 arquivo por vez.",
                                   self.currentFolderName];
    } else if (self.isScanning) {
        float ratio = self.totalFilesCount > 0 ? (float)totalAll / (float)self.totalFilesCount : 0.0f;
        self.progressView.progress = ratio;
        self.progressLabel.text = [NSString stringWithFormat:@"Analisando %lu / %u (%@) | FastFiles: %lu | Nao reconhecidos: %lu",
                                   (unsigned long)totalAll, self.totalFilesCount, self.currentFolderName,
                                   (unsigned long)totalFF, (unsigned long)totalUnrec];
    } else {
        NSUInteger validCount = 0;
        for (BO1FastFileEntryItem *item in self.allEntries) {
            const BO1FastFileAnalysisEntry *ep = item.entryPointer;
            if (ep && ep->overall_valid) validCount++;
        }
        self.progressView.progress = 1.0f;
        self.progressLabel.text = [NSString stringWithFormat:@"Concluido (%@): %lu/%u | FastFiles: %lu | Nao rec.: %lu | Validos: %lu | Erros: %lu",
                                   self.currentFolderName, (unsigned long)totalAll, self.totalFilesCount,
                                   (unsigned long)totalFF, (unsigned long)totalUnrec,
                                   (unsigned long)validCount, (unsigned long)totalErr];
    }
}

#pragma mark - UIDocumentPickerDelegate

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    (void)controller;
    NSURL *folderURL = [urls firstObject];
    if (!folderURL) return;
    [self startAnalyzingFolderURL:folderURL];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller {
    (void)controller;
}

- (void)startAnalyzingFolderURL:(NSURL *)folderURL {
    uint64_t myGen = [self bumpScanGeneration];

    self.currentFolderName = folderURL.lastPathComponent ?: @"Pasta selecionada";
    self.totalFilesCount = 0;
    self.isScanning = YES;
    [self.allEntries removeAllObjects];
    [self.fastFileEntries removeAllObjects];
    [self.unrecognizedEntries removeAllObjects];
    [self.errorEntries removeAllObjects];
    [self updateProgressAndFilterHeaders];
    [self.tableView reloadData];

    __weak BO1FastFileManagerViewController *weakSelf = self;
    dispatch_async(self.scanQueue, ^{
        BO1FastFileManagerViewController *strongSelf = weakSelf;
        if (!strongSelf) return;

        BOOL folderScoped = [folderURL startAccessingSecurityScopedResource];
        NSMutableArray<BO1FastFileCandidate *> *discoveredFiles = [NSMutableArray array];

        @autoreleasepool {
            NSString *basePath = folderURL.path ?: @"";
            NSFileManager *fm = [NSFileManager defaultManager];
            NSDirectoryEnumerator<NSURL *> *enumerator = [fm enumeratorAtURL:folderURL
                                                 includingPropertiesForKeys:@[NSURLIsRegularFileKey]
                                                                    options:NSDirectoryEnumerationSkipsHiddenFiles
                                                               errorHandler:^BOOL(NSURL *url, NSError *err) {
                (void)url;
                (void)err;
                return YES;
            }];

            for (NSURL *itemURL in enumerator) {
                if ([strongSelf currentScanGeneration] != myGen) break;
                id isRegularObj = nil;
                if ([itemURL getResourceValue:&isRegularObj forKey:NSURLIsRegularFileKey error:nil] &&
                    [isRegularObj isKindOfClass:[NSNumber class]] &&
                    [(NSNumber *)isRegularObj boolValue]) {
                    NSString *itemPath = itemURL.path ?: @"";
                    NSString *relName = itemURL.lastPathComponent ?: @"arquivo";
                    if (basePath.length > 0 && [itemPath hasPrefix:basePath] && itemPath.length > basePath.length + 1) {
                        NSString *candidateName = [itemPath substringFromIndex:basePath.length + 1];
                        if (candidateName.length > 0) relName = candidateName;
                    }
                    BO1FastFileCandidate *cand = [[BO1FastFileCandidate alloc] init];
                    cand.url = itemURL;
                    cand.relativeName = relName;
                    [discoveredFiles addObject:cand];
                }
            }
        }

        [discoveredFiles sortUsingComparator:^NSComparisonResult(id objA, id objB) {
            BO1FastFileCandidate *a = (BO1FastFileCandidate *)objA;
            BO1FastFileCandidate *b = (BO1FastFileCandidate *)objB;
            return [a.relativeName localizedCaseInsensitiveCompare:b.relativeName];
        }];

        uint32_t totalCount = (uint32_t)[discoveredFiles count];
        dispatch_async(dispatch_get_main_queue(), ^{
            BO1FastFileManagerViewController *mainSelf = weakSelf;
            if (!mainSelf || [mainSelf currentScanGeneration] != myGen) return;
            mainSelf.totalFilesCount = totalCount;
            [mainSelf updateProgressAndFilterHeaders];
        });

        // Processar rigorosamente UM arquivo por vez, sem carregar todos na memoria e sem alterar originais
        for (NSUInteger i = 0; i < [discoveredFiles count]; i++) {
            if ([strongSelf currentScanGeneration] != myGen) break;

            @autoreleasepool {
                BO1FastFileCandidate *cand = discoveredFiles[i];
                NSURL *fileURL = cand.url;
                NSString *relName = cand.relativeName;
                BO1FastFileEntryItem *rowItem = [[BO1FastFileEntryItem alloc] init];

                BOOL fileScoped = [fileURL startAccessingSecurityScopedResource];
                NSError *coordErr = nil;
                NSFileCoordinator *coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
                __block BOOL analyzed = NO;

                [coordinator coordinateReadingItemAtURL:fileURL
                                                options:NSFileCoordinatorReadingWithoutChanges
                                                  error:&coordErr
                                             byAccessor:^(NSURL *newURL) {
                    const char *fsPath = [newURL fileSystemRepresentation];
                    [rowItem analyzeFileAtPath:fsPath displayName:[relName UTF8String]];
                    analyzed = YES;
                }];

                if (!analyzed) {
                    const char *fallbackPath = [fileURL fileSystemRepresentation];
                    [rowItem analyzeFileAtPath:fallbackPath displayName:[relName UTF8String]];
                }

                if (fileScoped) {
                    [fileURL stopAccessingSecurityScopedResource];
                }

                dispatch_async(dispatch_get_main_queue(), ^{
                    BO1FastFileManagerViewController *mainSelf = weakSelf;
                    if (!mainSelf || [mainSelf currentScanGeneration] != myGen) return;

                    const BO1FastFileAnalysisEntry *ep = rowItem.entryPointer;
                    [mainSelf.allEntries addObject:rowItem];
                    if (ep && ep->is_fastfile) {
                        [mainSelf.fastFileEntries addObject:rowItem];
                    } else {
                        [mainSelf.unrecognizedEntries addObject:rowItem];
                    }
                    if (!ep || !ep->overall_valid) {
                        [mainSelf.errorEntries addObject:rowItem];
                    }

                    [mainSelf updateProgressAndFilterHeaders];
                    [mainSelf.tableView reloadData];
                });
            }
        }

        if (folderScoped) {
            [folderURL stopAccessingSecurityScopedResource];
        }

        dispatch_async(dispatch_get_main_queue(), ^{
            BO1FastFileManagerViewController *mainSelf = weakSelf;
            if (!mainSelf || [mainSelf currentScanGeneration] != myGen) return;
            mainSelf.isScanning = NO;
            [mainSelf updateProgressAndFilterHeaders];
            [mainSelf.tableView reloadData];
        });
    });
}

#pragma mark - Exportacao TXT / JSON

- (void)buildCurrentReportStruct:(BO1FastFileManagerReport *)outReport {
    FFM_ReportInit(outReport, [self.currentFolderName UTF8String]);
    outReport->total_files = self.totalFilesCount > 0 ? self.totalFilesCount : (uint32_t)[self.allEntries count];
    for (BO1FastFileEntryItem *item in self.allEntries) {
        const BO1FastFileAnalysisEntry *ep = item.entryPointer;
        if (ep) {
            FFM_ReportAppendEntry(outReport, ep);
        }
    }
}

- (void)onExportTXTPressed:(UIButton *)sender {
    BO1FastFileManagerReport report;
    [self buildCurrentReportStruct:&report];
    NSString *outPath = [NSTemporaryDirectory() stringByAppendingPathComponent:@"fastfile_manager_report.txt"];
    int ok = FFM_WriteReportTXTToFile(&report, [outPath fileSystemRepresentation]);
    FFM_ReportFree(&report);
    if (ok) {
        [self shareExportedFileAtPath:outPath sourceButton:sender];
    }
}

- (void)onExportJSONPressed:(UIButton *)sender {
    BO1FastFileManagerReport report;
    [self buildCurrentReportStruct:&report];
    NSString *outPath = [NSTemporaryDirectory() stringByAppendingPathComponent:@"fastfile_manager_report.json"];
    int ok = FFM_WriteReportJSONToFile(&report, [outPath fileSystemRepresentation]);
    FFM_ReportFree(&report);
    if (ok) {
        [self shareExportedFileAtPath:outPath sourceButton:sender];
    }
}

- (void)shareExportedFileAtPath:(NSString *)filePath sourceButton:(UIButton *)sender {
    NSURL *fileURL = [NSURL fileURLWithPath:filePath];
    UIActivityViewController *avc = [[UIActivityViewController alloc] initWithActivityItems:@[fileURL]
                                                                      applicationActivities:nil];
    if (avc.popoverPresentationController && sender) {
        avc.popoverPresentationController.sourceView = sender;
        avc.popoverPresentationController.sourceRect = sender.bounds;
    }
    [self presentViewController:avc animated:YES completion:nil];
}

#pragma mark - UITableViewDataSource / UITableViewDelegate

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tableView {
    (void)tableView;
    if (self.filterSegmented.selectedSegmentIndex == 0) {
        return 2; // Secao 0: FastFiles | Secao 1: Nao reconhecidos
    }
    return 1;
}

- (NSString *)headerTitleForSection:(NSInteger)section {
    NSInteger filter = self.filterSegmented.selectedSegmentIndex;
    if (filter == 0) {
        return section == 0
            ? [NSString stringWithFormat:@"FASTFILES IDENTIFICADOS (%lu)", (unsigned long)[self.fastFileEntries count]]
            : [NSString stringWithFormat:@"ARQUIVOS NAO RECONHECIDOS (%lu)", (unsigned long)[self.unrecognizedEntries count]];
    } else if (filter == 1) {
        return [NSString stringWithFormat:@"FASTFILES IDENTIFICADOS (%lu)", (unsigned long)[self.fastFileEntries count]];
    } else if (filter == 2) {
        return [NSString stringWithFormat:@"ARQUIVOS NAO RECONHECIDOS (%lu)", (unsigned long)[self.unrecognizedEntries count]];
    } else {
        return [NSString stringWithFormat:@"ARQUIVOS COM ERRO (%lu)", (unsigned long)[self.errorEntries count]];
    }
}

- (UIView *)tableView:(UITableView *)tableView viewForHeaderInSection:(NSInteger)section {
    BO1FastFileSectionHeaderView *hdr =
        (BO1FastFileSectionHeaderView *)[tableView dequeueReusableHeaderFooterViewWithIdentifier:@"FFMSectionHeader"];
    if (!hdr) {
        hdr = [[BO1FastFileSectionHeaderView alloc] initWithReuseIdentifier:@"FFMSectionHeader"];
    }
    hdr.sectionTitleLabel.text = [self headerTitleForSection:section];
    return hdr;
}

- (CGFloat)tableView:(UITableView *)tableView heightForHeaderInSection:(NSInteger)section {
    (void)tableView;
    (void)section;
    return 28.0;
}

- (NSArray<BO1FastFileEntryItem *> *)entriesForSection:(NSInteger)section {
    NSInteger filter = self.filterSegmented.selectedSegmentIndex;
    if (filter == 0) {
        return section == 0 ? self.fastFileEntries : self.unrecognizedEntries;
    } else if (filter == 1) {
        return self.fastFileEntries;
    } else if (filter == 2) {
        return self.unrecognizedEntries;
    }
    return self.errorEntries;
}

- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section {
    (void)tableView;
    return (NSInteger)[[self entriesForSection:section] count];
}

- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)indexPath {
    BO1FastFileManagerCell *cell = [tableView dequeueReusableCellWithIdentifier:@"FFMCell" forIndexPath:indexPath];
    NSArray<BO1FastFileEntryItem *> *list = [self entriesForSection:indexPath.section];
    if (indexPath.row >= 0 && (NSUInteger)indexPath.row < [list count]) {
        BO1FastFileEntryItem *item = list[indexPath.row];
        [cell configureWithEntry:item.entryPointer];
    }
    return cell;
}

- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)indexPath {
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    NSArray<BO1FastFileEntryItem *> *list = [self entriesForSection:indexPath.section];
    if (indexPath.row < 0 || (NSUInteger)indexPath.row >= [list count]) return;

    BO1FastFileEntryItem *item = list[indexPath.row];

    BO1FastFileDetailViewController *detailVC = [[BO1FastFileDetailViewController alloc] init];
    detailVC.entryItem = item;
    detailVC.modalPresentationStyle = UIModalPresentationPageSheet;
    [self presentViewController:detailVC animated:YES completion:nil];
}

@end
#endif
