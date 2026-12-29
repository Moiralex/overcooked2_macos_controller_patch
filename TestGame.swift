import Foundation

// Run the same view model and bundled backend without opening any windows.
@main struct TestGame {
    @MainActor static func main() async throws {
        let fm=FileManager.default
        let base=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        let game=base.appendingPathComponent("Game.app")
        let dll=game.appendingPathComponent("Contents/Resources/Data/Managed/Assembly-CSharp.dll")
        let exe=game.appendingPathComponent("Contents/MacOS/Overcooked2")
        let plugin=dll.deletingLastPathComponent().appendingPathComponent("libOC2Native.dylib")
        try fm.createDirectory(at:dll.deletingLastPathComponent(),withIntermediateDirectories:true)
        defer {try? fm.removeItem(at:base)}
        try fm.createDirectory(at:exe.deletingLastPathComponent(),withIntermediateDirectories:true)
        try Data().write(to:exe)
        let stock=try Data(contentsOf:URL(fileURLWithPath:CommandLine.arguments[1]))
        let state=GameState()
        state.path=game.path
        @MainActor func update(_ action:String="inspect") async throws {
            state.update(action)
            while state.busy {try await Task.sleep(nanoseconds:10_000_000)}
        }
        try await update()
        precondition(state.current==nil && !state.problem.isEmpty)
        try stock.write(to:dll)
        try await update()
        precondition(state.current?.original==true && state.current?.restore==false)
        precondition(state.current?.action(state.direct,state.logs)=="Patch game")
        precondition(state.direct && !state.logs)
        try await update("install")
        precondition(state.current?.mode=="direct" && state.current?.restore==true)
        precondition(!state.logs && state.current?.action(true,false)==nil)
        state.logs=true
        precondition(state.current?.action(true,true)=="Apply changes")
        try await update("install")
        precondition(state.current?.diagnostics==true)
        state.logs=false
        try await update("install")
        precondition(state.current?.diagnostics==false)
        try fm.removeItem(at:plugin)
        try await update()
        precondition(state.current?.action(true,false)=="Repair patch")
        try await update("install")
        precondition(state.current?.missing==false)
        state.direct=false
        try await update("install")
        precondition(state.current?.mode=="native" && !state.direct)
        try await update("restore")
        let restored=try Data(contentsOf:dll)
        precondition(state.current?.original==true && state.current?.restore==false && stock==restored)
        print("GUI model passed detection, patch, diagnostics, repair, mode switching and restore")
    }
}
