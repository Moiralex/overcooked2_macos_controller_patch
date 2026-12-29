import SwiftUI
private typealias LocalState<Value> = SwiftUI.State<Value>

struct Installation: Decodable, Equatable {
    let mode, build: String
    let diagnostics, upgrade, missing, restore: Bool
    var original: Bool { mode=="original" }
    var title: String {
        if original { return "Original game" }
        if missing { return "Controller library missing" }
        if upgrade { return "Earlier patch installed" }
        return mode=="direct" ? "Patched · Physical controllers" : "Patched · Steam Input"
    }
    func action(_ direct:Bool, _ logs:Bool) -> String? {
        if original { return "Patch game" }
        if upgrade { return "Upgrade patch" }
        if missing { return "Repair patch" }
        if direct != (mode=="direct") || logs != diagnostics { return "Apply changes" }
        return nil
    }
}

enum Backend {
    static func run(_ action:String, _ path:String, direct:Bool=true, logs:Bool=false) throws -> Data {
        guard let root=Bundle.main.resourceURL else {throw Issue("App resources missing.")}
        let process=Process(), pipe=Pipe()
        process.executableURL=root.appendingPathComponent("runtime/bin/python3.11")
        process.arguments=["-BESs",root.appendingPathComponent("patch.py").path,action,"--app",path]
            + (direct ? ["--direct"] : []) + (logs ? ["--diagnostics"] : [])
        process.standardOutput=pipe
        process.standardError=pipe
        try process.run()
        let data=pipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        guard process.terminationStatus==0 else {
            let error=String(decoding:data,as:UTF8.self).components(separatedBy:"error: ").last
            throw Issue(error ?? "Cannot inspect game files.")
        }
        return data
    }
    static func inspect(_ path:String) throws -> Installation {
        try JSONDecoder().decode(Installation.self,from:run("inspect",path))
    }
}

@MainActor final class GameState: ObservableObject {
    @Published var path = UserDefaults.standard.string(forKey:"game") ??
        FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/Steam/steamapps/common/Overcooked! 2/Overcooked2.app").path
    @Published var current:Installation?
    @Published var direct=true
    @Published var logs=false
    @Published var busy=false
    @Published var message=""
    @Published var problem=""
    func update(_ action:String="inspect") {
        guard !busy else {return}
        busy=true
        let target=path, physical=direct, debug=logs
        Task {
            defer {busy=false}
            do {
                let info=try await Task.detached {
                    if action != "inspect" {
                        _=try Backend.run(action,target,direct:physical,logs:debug)
                    }
                    return try Backend.inspect(target)
                }.value
                if current != info || action != "inspect" {
                    logs = !info.upgrade && info.diagnostics
                    direct = info.original || info.upgrade || info.mode=="direct"
                }
                current=info
                problem=""
                message = action=="inspect" ? "" : action=="restore" ? "Original game restored." : "Verified. You can now launch from Steam."
            } catch {
                problem=error.localizedDescription
                if action=="inspect" { current=nil }
            }
        }
    }
    func choose() {
        let picker=NSOpenPanel()
        picker.allowedContentTypes=[.applicationBundle]
        picker.message="Select Overcooked2.app"
        if picker.runModal() == .OK, let url=picker.url {
            path=url.path
            UserDefaults.standard.set(path,forKey:"game")
            current=nil
            update()
        }
    }
}

struct GamePanel:View {
    @StateObject var game=GameState()
    @LocalState private var confirm=false
    var body: some View {
        VStack(alignment:.leading,spacing:18) {
            HStack {
                Image(systemName:game.current==nil ? "questionmark.folder" : "checkmark.seal.fill")
                    .font(.largeTitle).foregroundStyle(game.current==nil ? Color.secondary : Color.green)
                VStack(alignment:.leading) {
                    Text(game.current?.title ?? (game.busy ? "Checking game…" : "Game unavailable")).font(.title2.bold())
                    if let info=game.current {
                        Text("Build "+info.build.prefix(12)).font(.caption.monospaced()).foregroundStyle(.secondary)
                    }
                }
                Spacer()
                if game.busy {ProgressView().controlSize(.small)}
                Button {game.update()} label:{Image(systemName:"arrow.clockwise")}.help("Refresh game status")
            }
            HStack {
                Text(game.path).lineLimit(2).truncationMode(.middle).help(game.path)
                Spacer()
                Button("Choose game…"){game.choose()}
            }
            Divider()
            if let info=game.current {
                Picker("Input source",selection:$game.direct) {
                    Text("Physical controllers").tag(true)
                    Text("Steam Input").tag(false)
                }.pickerStyle(.segmented)
                Toggle("Enable input diagnostics",isOn:$game.logs)
                Text("Writes controller and movement details to Unity’s Player.log. Quit the game before applying changes.")
                    .foregroundStyle(.secondary)
                Spacer()
                HStack {
                    if info.restore {Button("Restore original…"){confirm=true}}
                    Spacer()
                    if let label=info.action(game.direct,game.logs) {
                        Button(label){game.update("install")}.buttonStyle(.borderedProminent)
                    }
                }
            } else {
                Text("Choose the Overcooked! 2 application or refresh after a Steam update.")
            }
            if !game.problem.isEmpty {
                ScrollView { Text(game.problem).foregroundStyle(.red).textSelection(.enabled) }
            }
            else { Text(game.message).foregroundStyle(.secondary) }
            Spacer(minLength:0)
        }.padding(24).disabled(game.busy)
        .onAppear {game.update()}
        .onReceive(NotificationCenter.default.publisher(for:NSApplication.didBecomeActiveNotification)) { _ in
            if !confirm {game.update()}
        }
        .alert("Restore the original game?",isPresented:$confirm) {
            Button("Restore",role:.destructive){game.update("restore")}
            Button("Cancel",role:.cancel){}
        } message:{Text("The patch will be removed. Saved controller profiles will be kept.")}
    }
}

struct Controllers:View {
    @LocalState private var reader:Devices?
    @LocalState private var connected=[Sample]()
    @LocalState private var saved=[Profile]()
    @LocalState private var draft=Profile(vid:0,pid:0,name:"")
    @LocalState private var note=""
    @LocalState private var learning:Int?
    private var sample:Sample? {connected.first{$0.profile.id==draft.id}}
    private var choices:[Profile] {
        var list=saved
        for pad in connected where !list.contains(where:{$0.id==pad.profile.id}) {list.append(pad.profile)}
        return list
    }
    func scan() {
        connected=reader?.scan() ?? []
        if draft.vid==0, let p=choices.first {draft=p}
        if let i=learning, let key=sample?.buttons.first(where:{$0.value})?.key {
            draft.buttons[i]=key
            learning=nil
            note="Assigned button \(key). Save the profile to keep this change."
        }
    }
    func save(_ reset:Bool=false) {
        do {
            var list=try Profile.load()
            list.removeAll{$0.id==draft.id}
            if !reset {list.append(draft)}
            try Profile.save(list)
            saved=list
            if reset {draft=sample?.profile ?? list.first ?? Profile(vid:0,pid:0,name:"")}
            learning=nil
            note=reset ? "Saved overrides removed." : "Saved. Restart Overcooked to use this profile."
        } catch {note=error.localizedDescription}
    }
    func importMapping() {
        let picker=NSOpenPanel()
        picker.message="Choose gamecontrollerdb.txt"
        guard picker.runModal() == .OK, let url=picker.url, let s=sample else {return}
        do {
            draft=try draft.importing(String(contentsOf:url,encoding:.utf8),axes:s.axes.keys.sorted(),buttons:s.buttons.keys.sorted())
            note="Check the imported controls before saving."
        } catch {note=error.localizedDescription}
    }
    var body:some View {
        VStack(alignment:.leading,spacing:10) {
            Text("Profiles apply to physical controllers of the same model.").foregroundStyle(.secondary)
            if draft.vid==0 {
                Spacer()
                Image(systemName:"gamecontroller").font(.largeTitle).frame(maxWidth:.infinity)
                Text("Connect a USB or Bluetooth gamepad to begin.").frame(maxWidth:.infinity)
                Spacer()
            } else {
                HStack {
                    Menu(draft.name+" · "+draft.id) {
                        ForEach(choices) {p in
                            Button(p.name+" · "+p.id){draft=p; learning=nil; note=""}
                        }
                    }
                    Text(sample==nil ? "Offline" : "Connected").foregroundStyle(sample==nil ? Color.secondary : Color.green)
                }
                ScrollView {
                    VStack(alignment:.leading,spacing:12) {
                        HStack {
                            Text("Sticks").font(.headline)
                            Spacer()
                            Button("Capture neutral position") {
                                for i in 0..<4 {
                                    if let v=sample?.value(draft,i), abs(v)<=0.5 {draft.center[i]=Int((v*1000).rounded())}
                                }
                                note="Neutral positions captured for axes within half travel. Save to apply."
                            }.disabled(sample==nil)
                        }
                        HStack {
                            Text("Dead zone")
                            Slider(value:$draft.dead,in:0...0.8,step:0.01)
                            Text(draft.dead,format:.percent.precision(.fractionLength(0))).monospacedDigit()
                        }
                        ForEach(0..<4,id:\.self) { i in axisRow(i) }
                        if !draft.builtIn {
                            TextField("Unity device name",text:$draft.name)
                            Button("Import SDL mapping…"){importMapping()}.disabled(sample==nil)
                        }
                        Divider()
                        Text("Buttons").font(.headline)
                        Text(draft.builtIn ? "Choose the physical Xbox-equivalent button for each action." : "Choose Learn and press a button, or enter its HID number. Zero uses the hat for directions and disables other buttons.")
                        ForEach(5..<20,id:\.self) { i in buttonRow(i) }
                    }.padding(.trailing,10)
                }
                HStack {
                    Button("Reset profile"){save(true)}
                    Spacer()
                    Button("Save profile"){save()}.buttonStyle(.borderedProminent).disabled(!draft.valid)
                }
            }
            Text(note).font(.callout)
        }.padding(20)
        .onAppear {
            reader=Devices()
            do {saved=try Profile.load()} catch {note=error.localizedDescription}
            scan()
        }
        .onDisappear { reader=nil; learning=nil }
        .onReceive(Timer.publish(every:0.12,on:.main,in:.common).autoconnect()) {_ in scan()}
    }
    func axisRow(_ i:Int) -> some View {
        HStack {
            Text(axisNames[i]).frame(width:65,alignment:.leading)
            if !draft.builtIn {
                Picker("",selection:$draft.axes[i]) {
                    ForEach(48..<57,id:\.self) { n in Text(usageNames[n-48]).tag(n) }
                }.labelsHidden().frame(width:88)
            }
            let v=sample?.value(draft,i).map{draft.preview($0,i)}
            ProgressView(value:((v ?? 0)+1)/2)
            Text(v.map{String(format:"%+.2f",$0)} ?? "—").monospacedDigit().frame(width:50)
            Toggle("Invert",isOn:Binding(get:{draft.invert[i]==1},set:{draft.invert[i]=$0 ? 1 : 0}))
        }
    }
    func buttonRow(_ i:Int) -> some View {
        HStack {
            Text(controls[i-5]).frame(width:65,alignment:.leading)
            if draft.builtIn {
                Picker("",selection:$draft.buttons[i]) {
                    ForEach(5..<20,id:\.self){ n in Text(controls[n-5]).tag(n) }
                }.labelsHidden()
            } else {
                TextField("Usage",value:$draft.buttons[i],format:.number).frame(width:70)
                Button(learning==i ? "Cancel" : "Learn"){ learning = learning==i ? nil : i }.disabled(sample==nil)
                if sample?.buttons[draft.buttons[i]]==true {Text("Pressed").foregroundStyle(.green)}
            }
        }
    }
}

#if !TESTING
@main struct Setup {
    static func main() throws {
        if CommandLine.arguments.count==3 && CommandLine.arguments[1]=="--inspect" {
            print(try Backend.inspect(CommandLine.arguments[2]).title)
            return
        }
        ControllerApp.main()
    }
}
#endif
struct ControllerApp:App {
    var body:some Scene {
        Window("Overcooked! 2 · Controller Setup",id:"setup") {
            TabView {
                GamePanel().tabItem{Label("Game",systemImage:"fork.knife")}
                Controllers().tabItem{Label("Controllers",systemImage:"gamecontroller")}
            }.padding(16).frame(minWidth:600,minHeight:510)
        }.defaultSize(width:660,height:580).windowResizability(.contentMinSize)
    }
}
