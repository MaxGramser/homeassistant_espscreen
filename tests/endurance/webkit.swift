// A window with Safari's own engine that opens one page and nothing else (tests/test_editor_endurance.py). It stands behind
// everything, cannot be seen or clicked, and keeps nothing: the person at this Mac does not notice it, and their Safari
// has no part in it. WebKit draws nothing in a window that is covered, so it is told not to look for that.
import Cocoa
import WebKit

let app = NSApplication.shared
app.setActivationPolicy(.accessory)
let settings = WKWebViewConfiguration()
settings.websiteDataStore = .nonPersistent()
let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1440, height: 900), styleMask: [.borderless], backing: .buffered, defer: false)
window.ignoresMouseEvents = true
window.alphaValue = 0.01
let view = WKWebView(frame: window.contentView!.bounds, configuration: settings)
let covered = NSSelectorFromString("_setWindowOcclusionDetectionEnabled:")
if view.responds(to: covered) {
  typealias Setter = @convention(c) (AnyObject, Selector, Bool) -> Void
  unsafeBitCast(view.method(for: covered), to: Setter.self)(view, covered, false)
}
window.contentView!.addSubview(view)
window.orderBack(nil)
view.load(URLRequest(url: URL(string: CommandLine.arguments[1])!))
app.run()
