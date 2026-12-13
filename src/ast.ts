export interface ASTNode {
    type: string;
    value?: string;
    children?: ASTNode[];
}

export function formatTree(root: ASTNode): string {
    const lines: string[] = [];

    function visit(node: ASTNode, depth: number): void {
        const indent = "  ".repeat(depth);
        const label = node.value === undefined ? node.type : `${node.type} (${node.value})`;
        lines.push(indent + label);
        for (const child of node.children ?? []) {
            visit(child, depth + 1);
        }
    }

    visit(root, 0);
    return lines.join("\n") + "\n";
}
