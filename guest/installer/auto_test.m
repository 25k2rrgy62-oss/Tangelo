// SPDX-License-Identifier: GPL-3.0-or-later
//
// The iOS side of Tangelo's automatic test (app/fork/src, AutoTest.java), which opens Apple's
// apps one by one and scrolls in some, the same way on every build. The app writes what it asks
// for to .auto-test in the inbox, "SEQ open BUNDLE" or "SEQ home", and sends the quick action
// 'T'. The answer is .auto-test-answer: "SEQ MS", how long after the asking the app, or the Home
// Screen, was the one in front, or a word for why it is not. Included by idroid-installd.m.

#include <time.h>

static double autoTestNow(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }

// Asked twenty times a second: each asking is a message to SpringBoard, which has the opening to do.
static NSString *autoTestWait(double since, double most, BOOL (^there)(NSString *front)) {
  for (;;) {
    if (there(frontmostApplication())) return [NSString stringWithFormat:@"%.0f", autoTestNow() - since];
    if (autoTestNow() - since > most) return @"late";
    usleep(50 * 1000);
  }
}

static void answerAutoTest(void) {
  NSString *asked = [NSString stringWithContentsOfFile:[kInbox stringByAppendingPathComponent:@".auto-test"]
                                              encoding:NSUTF8StringEncoding error:nil];
  NSArray<NSString *> *words = [asked componentsSeparatedByString:@" "];
  if (words.count < 2) return;
  double since = autoTestNow();
  NSString *answer = @"unknown";
  if ([words[1] isEqual:@"home"]) {
    answer = autoTestWait(since, 2500, ^BOOL(NSString *front) {
      return !front.length || [front isEqual:@"com.apple.springboard"];
    });
  } else if ([words[1] isEqual:@"open"] && words.count == 3 && [words[2] hasPrefix:@"com.apple."]) {
    LSApplicationWorkspace *ws = [NSClassFromString(@"LSApplicationWorkspace") defaultWorkspace];
    if (![ws applicationIsInstalled:words[2]])
      answer = @"missing";
    else if (![ws openApplicationWithBundleID:words[2]])
      answer = @"refused";
    else
      answer = autoTestWait(since, 8000, ^BOOL(NSString *front) { return [front isEqual:words[2]]; });
  }
  [[NSString stringWithFormat:@"%@ %@", words[0], answer]
      writeToFile:[kInbox stringByAppendingPathComponent:@".auto-test-answer"]
       atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

static void runAutoTest(void) {
  static dispatch_queue_t queue;
  static dispatch_once_t once;
  dispatch_once(&once, ^{ queue = dispatch_queue_create("app.tangelo.auto-test", DISPATCH_QUEUE_SERIAL); });
  dispatch_async(queue, ^{ @autoreleasepool { answerAutoTest(); } });
}
