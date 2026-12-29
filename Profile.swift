import Foundation
import IOKit.hid

let controls = ["Up","Down","Left","Right","Start","Back","L3","R3","LB","RB","Home","A","B","X","Y"]
let sdlKeys = ["dpup","dpdown","dpleft","dpright","start","back","leftstick","rightstick","leftshoulder","rightshoulder","guide","a","b","x","y"]
let axisNames = ["Left X","Left Y","Right X","Right Y"]
let usageNames = ["X","Y","Z","Rx","Ry","Rz","Slider","Dial","Wheel"]

struct Profile: Codable, Equatable, Identifiable {
    var vid, pid: Int
    var name: String
    var dead = 0.0
    var center = [0,0,0,0]
    var invert = [0,0,0,0]
    var axes = [48,49,51,52]
    var buttons = Array(0..<20)
    var id: String { String(format:"%04x:%04x", vid,pid) }
    var builtIn: Bool { ["045e:028e","054c:05c4","054c:0268","0e8f:0003"].contains(id) }

    init(vid: Int, pid: Int, name: String) {
        self.vid=vid
        self.pid=pid
        self.name=name
        if !builtIn {
            buttons = Array(repeating:0,count:9)+[9,10,7,8,5,6,11,1,2,3,4]
        } else if ["054c:05c4","054c:0268"].contains(id) {
            axes = [48,49,50,53]
        } else if id=="0e8f:0003" {
            axes = [48,49,53,50]
        }
    }

    func preview(_ raw:Double, _ i:Int) -> Double {
        let neutral=Double(center[i])/1000
        let delta=raw-neutral
        let scaled=delta/(delta<0 ? 1+neutral : 1-neutral)
        let magnitude=max(0,min(1,(abs(scaled)-dead)/(1-dead)))
        return (scaled<0) != (invert[i]==1) ? -magnitude : magnitude
    }

    var valid: Bool {
        (1...65535).contains(vid) && (0...65535).contains(pid) &&
        !name.isEmpty && name.utf8.count<256 && (0...0.8).contains(dead) &&
        center.count==4 && center.allSatisfy{ (-500...500).contains($0) } &&
        invert.count==4 && invert.allSatisfy{ (0...1).contains($0) } &&
        axes.count==4 && axes.allSatisfy{ (48...56).contains($0) } &&
        buttons.count==20 && buttons.allSatisfy{ (0...(builtIn ? 19 : 255)).contains($0) }
    }

    static let path = FileManager.default.homeDirectoryForCurrentUser
        .appendingPathComponent("Library/Application Support/OC2Native/profiles.plist")

    static func load(_ file: URL = path) throws -> [Profile] {
        if !FileManager.default.fileExists(atPath:file.path) { return [] }
        let items = try PropertyListDecoder().decode([Profile].self,from:Data(contentsOf:file))
        guard items.count<=64, items.allSatisfy({$0.valid}) else { throw Issue("Invalid controller profiles.") }
        return items
    }

    static func save(_ items: [Profile], to file: URL = path) throws {
        guard items.count<=64, items.allSatisfy({$0.valid}) else { throw Issue("Check the profile fields. Up to 64 profiles are supported.") }
        try FileManager.default.createDirectory(at:file.deletingLastPathComponent(),withIntermediateDirectories:true)
        try PropertyListEncoder().encode(items).write(to:file,options:.atomic)
    }

    // SDL numbers axes and buttons from zero. Convert to the connected HID usages.
    func importing(_ database:String, axes available:[Int], buttons sources:[Int]) throws -> Profile {
        guard !builtIn else { throw Issue("Use the built-in report decoder for this controller.") }
        let match = String(format:"%04x0000%04x",UInt16(vid).byteSwapped,UInt16(pid).byteSwapped)
        for line in database.split(whereSeparator: \.isNewline) {
            let fields=line.split(separator:",")
            guard fields.count>2, fields[0].count==32,
                  fields[0].dropFirst(8).prefix(12).lowercased()==match,
                  fields.contains("platform:Mac OS X") else { continue }
            var p=self
            var mapped=Set<String>()
            for field in fields.dropFirst(2) {
                let pair=field.split(separator:":")
                guard pair.count==2 else { continue }
                let key=String(pair[0]), source=String(pair[1])
                if let i=["leftx","lefty","rightx","righty"].firstIndex(of:key),
                   source.first=="a", let n=Int(source.dropFirst().prefix(while: \.isNumber)), available.indices.contains(n) {
                    p.axes[i]=available[n]
                    p.invert[i]=source.hasSuffix("~") ? 1 : 0
                    mapped.insert(key)
                } else if let i=sdlKeys.firstIndex(of:key) {
                    if source.first=="b", let n=Int(source.dropFirst()), sources.indices.contains(n) {
                        p.buttons[i+5]=sources[n]
                        mapped.insert(key)
                    } else if i<4 && source==["h0.1","h0.4","h0.8","h0.2"][i] {
                        p.buttons[i+5]=0
                    }
                }
            }
            if mapped.isSuperset(of:["leftx","lefty","a","b"]) { return p }
        }
        throw Issue("No compatible Mac mapping for this controller. Map it manually.")
    }
}

struct Issue: LocalizedError {
    var errorDescription: String?
    init(_ text:String) { errorDescription=text }
}

final class Devices {
    let manager = IOHIDManagerCreate(nil,0)
    init() {
        let matches = [4,5].map { ["DeviceUsagePage":1,"DeviceUsage":$0] }
        IOHIDManagerSetDeviceMatchingMultiple(manager,matches as CFArray)
        IOHIDManagerScheduleWithRunLoop(manager,CFRunLoopGetMain(),CFRunLoopMode.commonModes.rawValue)
        IOHIDManagerOpen(manager,0)
    }
    deinit {
        IOHIDManagerUnscheduleFromRunLoop(manager,CFRunLoopGetMain(),CFRunLoopMode.commonModes.rawValue)
        IOHIDManagerClose(manager,0)
    }
    func scan() -> [Sample] {
        guard let devices=IOHIDManagerCopyDevices(manager) as? Set<IOHIDDevice> else {return []}
        return devices.compactMap(Sample.init).sorted { $0.profile.id < $1.profile.id }
    }
}

struct Sample {
    let profile: Profile
    var axes=[Int:Double]()
    var buttons=[Int:Bool]()
    init?(_ device:IOHIDDevice) {
        func prop(_ name:String) -> Any? { IOHIDDeviceGetProperty(device,name as CFString) }
        guard let vid=prop("VendorID") as? Int, let pid=prop("ProductID") as? Int,
              let name=prop("Product") as? String, prop("Transport") as? String != "Virtual",
              let elements=IOHIDDeviceCopyMatchingElements(device,nil,0) as? [IOHIDElement] else {return nil}
        profile=Profile(vid:vid,pid:pid,name:name.trimmingCharacters(in:.whitespaces))
        for e in elements where IOHIDElementGetType(e).rawValue<=4 {
            let page=IOHIDElementGetUsagePage(e), id=Int(IOHIDElementGetUsage(e))
            guard (page==1 && (48...56).contains(id)) || (page==9 && (1...255).contains(id)) else {continue}
            let reading = withUnsafeTemporaryAllocation(of: Unmanaged<IOHIDValue>.self, capacity:1) { ptr -> IOHIDValue? in
                guard IOHIDDeviceGetValue(device,e,ptr.baseAddress!) == 0 else {return nil}
                return ptr[0].takeUnretainedValue()
            }
            guard let value=reading, IOHIDValueGetLength(value)<=8 else {continue}
            let raw=Double(IOHIDValueGetIntegerValue(value))
            let lo=Double(IOHIDElementGetLogicalMin(e)), hi=Double(IOHIDElementGetLogicalMax(e))
            if page==9 { buttons[id]=raw != 0 }
            else if hi>lo { axes[id]=max(-1,min(1,2*(raw-lo)/(hi-lo)-1)) }
        }
    }
    func value(_ p:Profile,_ i:Int) -> Double? {
        guard let v=axes[p.axes[i]] else {return nil}
        return p.id=="045e:028e" && i%2==1 ? -v : v
    }
}
