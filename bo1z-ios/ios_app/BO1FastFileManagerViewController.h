#pragma once

#if defined(__APPLE__) && defined(__OBJC__)
#import <UIKit/UIKit.h>
#include "bo1_fastfile_manager.h"

@interface BO1FastFileManagerViewController : UIViewController <UIDocumentPickerDelegate, UITableViewDataSource, UITableViewDelegate>

@property (nonatomic, copy) void (^onCloseHandler)(void);

@end
#endif
