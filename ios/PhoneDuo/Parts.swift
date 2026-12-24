import PhoneDuoKit
import SwiftUI

/// A page: its title, a column of cards.
struct Page<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content
    init(_ title: String, @ViewBuilder content: () -> Content) { (self.title, self.content) = (title, content()) }
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) { content }
                .padding(.horizontal, 16)
                .padding(.bottom, 32)
                .deskColumn()
        }
        .background(Desk.page.ignoresSafeArea())
        .navigationTitle(title)
    }
}

/// Rows in one card, a hairline between them.
struct Rows<Content: View>: View {
    @ViewBuilder let content: Content
    var body: some View {
        VStack(spacing: 0) { content }.frame(maxWidth: .infinity).deskCard()
    }
}

struct Row<Trailing: View>: View {
    let title: String
    var detail: String?
    var symbol: String?
    @ViewBuilder let trailing: Trailing

    init(_ title: String, detail: String? = nil, symbol: String? = nil, @ViewBuilder trailing: () -> Trailing) {
        (self.title, self.detail, self.symbol, self.trailing) = (title, detail, symbol, trailing())
    }
    var body: some View {
        HStack(spacing: 12) {
            if let symbol { Image(systemName: symbol).font(.system(size: 17)).foregroundStyle(Desk.accentLight).frame(width: 26) }
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(size: 16, weight: .medium)).foregroundStyle(Desk.text)
                if let detail { Text(detail).font(.system(size: 13)).foregroundStyle(Desk.dim).fixedSize(horizontal: false, vertical: true) }
            }
            Spacer(minLength: 8)
            trailing
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 13)
        .frame(minHeight: 52)
        .contentShape(Rectangle())
        .overlay(alignment: .bottom) { Desk.hairline.frame(height: 0.5).padding(.leading, 16) }
    }
}
extension Row where Trailing == EmptyView {
    init(_ title: String, detail: String? = nil, symbol: String? = nil) { self.init(title, detail: detail, symbol: symbol) { EmptyView() } }
}

/// A row that only says something.
struct ValueRow: View {
    let title: String, value: String
    init(_ title: String, _ value: String) { (self.title, self.value) = (title, value) }
    var body: some View {
        Row(title) {
            Text(value).font(.system(size: 15)).foregroundStyle(Desk.dim).multilineTextAlignment(.trailing).textSelection(.enabled)
        }
    }
}

struct LinkRow<Destination: View>: View {
    let title: String, detail: String?, symbol: String
    @ViewBuilder let destination: Destination
    var body: some View {
        NavigationLink { destination } label: {
            Row(title, detail: detail, symbol: symbol) {
                Image(systemName: "chevron.right").font(.system(size: 13, weight: .semibold)).foregroundStyle(Desk.faint)
            }
        }
        .buttonStyle(.plain)
    }
}

struct Note: View {
    let text: String
    init(_ text: String) { self.text = text }
    var body: some View {
        Text(text).font(.system(size: 13)).foregroundStyle(Desk.dim).padding(.horizontal, 18).padding(.top, 8)
            .frame(maxWidth: .infinity, alignment: .leading).fixedSize(horizontal: false, vertical: true)
    }
}

/// Something that went wrong, where the person is looking.
struct Trouble: View {
    let text: String
    var body: some View {
        Label { Text(text).font(.system(size: 14)).textSelection(.enabled).fixedSize(horizontal: false, vertical: true) } icon: { Image(systemName: "exclamationmark.triangle.fill") }
            .foregroundStyle(Desk.warn).padding(14).frame(maxWidth: .infinity, alignment: .leading).deskCard(radius: 16)
    }
}

/// A feature's status, in the five words this project uses.
struct StatusBadge: View {
    let status: Feature.Status
    private var color: Color {
        switch status {
        case .tested: return Desk.good
        case .implemented: return Desk.accentLight
        case .experimental: return Desk.warn
        case .blocked: return Desk.bad
        case .notImplemented: return Desk.dim
        }
    }
    var body: some View {
        Text(status.rawValue).font(.system(size: 12, weight: .semibold)).foregroundStyle(color).lineLimit(1).fixedSize()
            .padding(.horizontal, 9).padding(.vertical, 4).background(color.opacity(0.14), in: Capsule())
    }
}

/// The status line at the top of a screen that belongs to a feature.
struct FeatureNote: View {
    let id: String
    init(_ id: String) { self.id = id }
    var body: some View {
        if let f = Feature.all.first(where: { $0.id == id }) {
            HStack(alignment: .top, spacing: 10) {
                StatusBadge(status: f.status)
                Text(f.evidence).font(.system(size: 13)).foregroundStyle(Desk.dim).fixedSize(horizontal: false, vertical: true)
            }
            .padding(.horizontal, 6).padding(.top, 8).padding(.bottom, 6)
        }
    }
}

/// The mark: a phone opened like a book, seen flat.
struct DuoFrame<Left: View, Right: View>: View {
    @ViewBuilder let left: Left
    @ViewBuilder let right: Right
    var body: some View {
        HStack(spacing: 2) {
            pane(left, .init(topLeading: 26, bottomLeading: 26, bottomTrailing: 5, topTrailing: 5))
            pane(right, .init(topLeading: 5, bottomLeading: 5, bottomTrailing: 26, topTrailing: 26))
        }
        .padding(5)
        .background(Color(red: 0.13, green: 0.14, blue: 0.17), in: RoundedRectangle(cornerRadius: 31, style: .continuous))
    }
    private func pane<V: View>(_ v: V, _ radii: RectangleCornerRadii) -> some View {
        let shape = UnevenRoundedRectangle(cornerRadii: radii, style: .continuous)
        return v.frame(maxWidth: .infinity, maxHeight: .infinity).background(Color.black).clipShape(shape)
    }
}
